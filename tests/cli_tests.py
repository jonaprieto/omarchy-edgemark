import json
import os
import subprocess
import sys
import tempfile
import unittest

BINARY = os.path.abspath(sys.argv.pop(1))


class CliTests(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.TemporaryDirectory()
        self.notes = os.path.join(self.home.name, "notes")
        os.mkdir(self.notes)

    def tearDown(self):
        self.home.cleanup()

    def run_app(self, *arguments, text="", ok=True):
        env = {"HOME": self.home.name, "PATH": os.environ["PATH"], "XDG_RUNTIME_DIR": self.home.name, "TMPDIR": self.home.name,
               "GIT_CONFIG_GLOBAL": os.path.join(self.home.name, "gitconfig"), "LANG": "C.UTF-8"}
        done = subprocess.run([BINARY, *arguments, *(["--folder", self.notes] if arguments[0] not in ("--help", "--version", "skill") else [])],
                              input=text, capture_output=True, text=True, env=env, timeout=30)
        self.assertEqual(done.returncode, 0 if ok else 1, done.stderr)
        return done.stdout if ok else done.stderr

    def test_help_and_version(self):
        self.assertIn("edgemark toggle", self.run_app("--help"))
        self.assertRegex(self.run_app("--version"), r"^edgemark \d+\.\d+\.\d+\n$")
        self.assertIn("unknown command", self.run_app("nonsense", ok=False))
        self.assertIn("needs an argument", self.run_app("show", ok=False))

    def test_writing_and_reading(self):
        self.assertEqual(self.run_app("new", "Plan", "Work", text="- [ ] call due:2020-01-02\n"), "Work/Plan.md\n")
        self.assertIn("already exists", self.run_app("new", "plan", "Work", ok=False))
        self.run_app("append", "Plan", text="more\n")
        with open(os.path.join(self.notes, "Work/Plan.md")) as file:
            self.assertEqual(file.read(), "# Plan\n\n- [ ] call due:2020-01-02\nmore\n")
        self.assertEqual(self.run_app("show", "plan"), "# Plan\n\n- [ ] call due:2020-01-02\nmore\n")
        listed = json.loads(self.run_app("list", "--json"))
        self.assertEqual([note["path"] for note in listed], ["Work/Plan.md"])
        self.assertIn("inside the notes folder", self.run_app("new", "Out", "../elsewhere", ok=False))
        self.assertEqual(self.run_app("list", "Work/"), "Work/Plan.md\n")
        self.assertEqual(json.loads(self.run_app("todos", "--json"))[0]["line"], 3)
        self.assertEqual(self.run_app("search", "MORE"), "Work/Plan.md\n")
        self.run_app("trash", "Work/Plan.md")
        self.assertEqual(self.run_app("list"), "")
        self.assertIn("no note called", self.run_app("show", "Plan", ok=False))

    def test_history(self):
        git = lambda *a: subprocess.run(["git", "-C", self.notes, "-c", "user.name=T", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false", *a], check=True, capture_output=True)
        self.run_app("new", "V", text="one\n")
        self.assertIn("no history", self.run_app("history", "V", ok=False))
        git("init", "-q")
        git("add", "-A")
        git("commit", "-qm", "first")
        self.run_app("append", "V", text="two\n")
        git("commit", "-qam", "second")
        versions = json.loads(self.run_app("history", "V", "--json"))
        self.assertEqual([one["message"] for one in versions], ["second", "first"])
        self.assertEqual(self.run_app("history", "V", versions[1]["commit"]), "# V\n\none\n")

    def test_sync_needs_setup_and_skill_installs(self):
        self.assertIn("sync is off", self.run_app("sync", ok=False))
        self.assertTrue(os.path.exists(self.run_app("skill", "install").split(" ", 1)[1].strip()))


unittest.main()
