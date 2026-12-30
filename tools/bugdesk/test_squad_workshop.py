"""Run the workshop against a loopback Desk with synthetic cards, drafts and chat providers."""
import contextlib
import json
from pathlib import Path
import tempfile
import threading
import unittest
from unittest import mock
import urllib.error
import urllib.request

import bugdesk as desk


ITEM = "three-and-four-player-experience"
API = "/api/workshops/" + ITEM


class SquadWorkshopTests(unittest.TestCase):
    def setUp(self):
        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        tmp = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        chats = mock.Mock(default_provider="codex")
        chats.available.return_value = {"codex": True}
        card = {"id": ITEM, "stage": "workshop", "workshop": {"url": "/workshops/" + ITEM}}
        ready = threading.Event()
        real_hook = desk.ThreadingHTTPServer.serve_forever

        def run(server):
            self.server = server
            self.url = f"http://127.0.0.1:{server.server_port}"
            ready.set()
            real_hook(server, poll_interval=0.02)

        stack.enter_context(mock.patch.object(desk.ThreadingHTTPServer, "serve_forever", run))
        stack.enter_context(mock.patch.multiple(desk, CHATS_DIR=tmp, CHATS=None, WORKSHOP_ANSWERS=tmp / "drafts",
                                                Chats=lambda *args: chats, albums_start=lambda: None,
                                                tailnet_names=lambda: [], load_roadmap=lambda: {"items": [card]}))
        thread = threading.Thread(target=desk.serve, args=(None, 0, False), daemon=True)
        thread.start()
        self.assertTrue(ready.wait(5))
        self.addCleanup(thread.join, 2)
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def fetch(self, path=API, data=None):
        body = json.dumps(data).encode() if data is not None else None
        req = urllib.request.Request(self.url + path, data=body, headers={"X-Bugdesk": "1", "Content-Type": "application/json"})
        with urllib.request.urlopen(req, timeout=5) as response:
            return response.read()

    def test_paired_choices_and_art(self):
        spec = json.loads(self.fetch())["spec"]
        self.assertTrue(spec["squad"]["evidence"])
        self.assertIn(b"workshop.js", self.fetch("/workshops/" + ITEM))
        self.assertIn(b"mountSquadWorkshop", self.fetch("/squad-workshop.js"))
        self.assertIn(b"sScene", self.fetch("/squad-workshop.css"))
        icons = {"heal", "bolt", "key", "handgun", "ammo", "shotgun", "herb", "grenade"}
        rows = spec["questions"]
        for a, b in zip(rows[::2], rows[1::2], strict=True):
            self.assertEqual((a["size"], b["size"]), (3, 4))
            self.assertEqual((a["section"], a["label"]), (b["section"], b["label"]))
            self.assertEqual([o["id"] for o in a["options"]], [o["id"] for o in b["options"]])
            for q in (a, b):
                self.assertIn(str(q["size"]), q["title"])
                self.assertGreaterEqual(len(q["options"]), 2)
                for opt in q["options"]:
                    preview = opt["preview"]
                    icons.add(preview["icon"])
                    icons.update(preview.get("icons", []))
                    self.assertLessEqual(preview.get("local", 2), q["size"])
                    self.assertNotIn(preview.get("local", 2), preview.get("empty", []))
                    for leader in preview.get("leaders", []):
                        self.assertIn(leader, range(1, len(preview["lines"]) + 1))
                    self.assertTrue(opt["detail"] and preview["banner"] and preview["prompt"] and preview["lines"])
                    self.assertNotIn("~", json.dumps(opt))
                    if preview["layout"] in ("table", "row", "rail", "grid", "focus", "ribbon", "stack"):
                        self.assertEqual(len(preview["lines"]), q["size"])
        for icon in icons:
            self.assertTrue(self.fetch("/workshops/squad/icons/" + icon + ".png").startswith(b"\x89PNG"))
        for face in ("chris_re6", "jill_classic", "sheva_andf", "wesker_re4"):
            self.assertTrue(self.fetch("/workshops/squad/portraits/" + face + ".png").startswith(b"\x89PNG"))
        for place in ("oil_refinery", "stilt_village", "palisade_village"):
            self.assertTrue(self.fetch("/workshops/squad/map_pictures/" + place + ".jpg").startswith(b"\xff\xd8"))
        with self.assertRaises(urllib.error.HTTPError) as err:
            self.fetch("/workshops/squad/adapter.json")
        self.assertEqual(err.exception.code, 404)

    def test_large_draft_and_separate_handoff(self):
        rows = json.loads(self.fetch())["spec"]["questions"]
        answers = {q["id"]: {"choice": q["options"][q["size"] - 3]["id"], "note": q["id"] + " " + "x" * 460}
                   for q in rows}
        before = {"answers": answers, "revision": 0, "ideas": "Keep pairs as they are."}
        self.assertGreater(len(json.dumps(before)), 65536)
        self.assertEqual(json.loads(self.fetch(data=before))["revision"], 1)
        self.assertEqual(json.loads(self.fetch())["answers"], answers)
        with self.assertRaises(urllib.error.HTTPError):
            self.fetch(data=before)
        handoff = desk.workshop_summary(ITEM, complete=True, revision=1)
        for q in rows:
            self.assertIn(q["title"] + " " + q["options"][q["size"] - 3]["title"], handoff)
            self.assertIn(answers[q["id"]]["note"], handoff)
        self.assertIn(before["ideas"], handoff)
        with self.assertRaises(desk.DeskError):
            desk.workshop_summary(ITEM, complete=True, revision=0)

    def test_edit_preserves_the_full_set_of_decisions(self):
        rows = json.loads(self.fetch())["spec"]["questions"]
        decisions = [q["title"].ljust(380, "x") for q in rows]
        self.assertGreater(len(json.dumps(decisions)), 65536)
        card = {"id": ITEM, "stage": "decided", "decisions": decisions}
        with mock.patch.object(desk, "change_roadmap", lambda edit: edit({"items": [card]})):
            self.fetch("/api/roadmap/item/" + ITEM + "/edit", {"decisions": decisions[1:]})
            self.assertEqual(card["decisions"], decisions[1:])


if __name__ == "__main__":
    unittest.main()
