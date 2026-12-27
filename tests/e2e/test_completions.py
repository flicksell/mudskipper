"""End-to-end tests for `mud completions` (cli.md, `mud completions`): each script is loaded
into its shell where that shell is installed."""

import os
import shutil
import subprocess
import unittest

import mudtest
from mudtest import MudTestCase


class CompletionsTest(MudTestCase):
    def _script(self, shell):
        res = self.mud("completions", shell)
        self.assertOk(res)
        path = self.tmp / f"completion.{shell}"
        path.write_text(res.out, encoding="utf-8")
        return path

    @unittest.skipIf(os.name == "nt" or not shutil.which("bash"), "needs bash")
    def test_bash_completes_commands_flags_and_topics(self):
        script = self._script("bash")
        probe = (
            'source "$1"\n'
            "complete_line() { COMP_WORDS=(\"$@\"); COMP_CWORD=$(($# - 1)); _mud;"
            ' echo "${COMPREPLY[*]}"; }\n'
            "complete_line mud bu\n"
            "complete_line mud -C somewhere help exist\n"
            "complete_line mud tree --w\n"
            "complete_line mud completions po\n"
        )
        out = subprocess.run(["bash", "-c", probe, "bash", str(script)], capture_output=True,
                             text=True, timeout=60)
        self.assertEqual(out.returncode, 0, msg=out.stderr)
        self.assertEqual(out.stdout.splitlines(), ["build", "existing-cmake", "--why", "powershell"])

    def test_help_and_the_guide_load_a_script_the_same_way(self):
        # Not `source <(...)` for bash: in its version 3.2, which macOS has, that reads nothing.
        ways = {"bash": 'eval "$(mud completions bash)"', "zsh": "source <(mud completions zsh)",
                "fish": "mud completions fish | source",
                "powershell": "mud completions powershell | Out-String | Invoke-Expression"}
        shown = self.mud("help", "completions")
        self.assertOk(shown)
        texts = {"help": shown.out}
        for page in ("contracts/cli.md", "new-project.md"):
            texts[page] = (mudtest.REPO / "docs" / page).read_text(encoding="utf-8").replace("\\|", "|")
        for shell, way in ways.items():
            res = self.mud("completions", shell)
            self.assertOk(res)
            for place, text in {**texts, "the script": res.out}.items():
                with self.subTest(shell=shell, place=place):
                    self.assertIn(way, text)

    @unittest.skipIf(os.name == "nt" or not shutil.which("bash"), "needs bash")
    def test_every_bash_loads_it_as_help_says(self):
        for bash in {"/bin/bash", shutil.which("bash")}:  # on macOS the first is 3.2
            if not os.path.exists(bash):
                continue
            with self.subTest(bash):
                env = {**self.env(), "PATH": f"{mudtest.MUD_BINARY.parent}{os.pathsep}{os.environ['PATH']}"}
                out = subprocess.run([bash, "-c", 'eval "$(mud completions bash)" && complete -p mud'],
                                     env=env, capture_output=True, text=True, timeout=60)
                self.assertEqual(out.returncode, 0, msg=out.stderr)
                self.assertIn("-F _mud mud", out.stdout)

    @unittest.skipIf(not shutil.which("zsh"), "needs zsh")
    def test_zsh_loads_the_script(self):
        script = self._script("zsh")
        probe = (f'autoload -U compinit && compinit -u -d "{self.tmp}/zcompdump" && '
                 f'source "{script}" && print -r -- "$_comps[mud]"')
        out = subprocess.run(["zsh", "-f", "-c", probe], capture_output=True, text=True,
                             timeout=60)
        self.assertEqual(out.returncode, 0, msg=out.stderr)
        self.assertEqual(out.stdout.strip(), "_mud")

    @unittest.skipIf(not shutil.which("fish"), "needs fish")
    def test_fish_parses_the_script(self):
        script = self._script("fish")
        out = subprocess.run(["fish", "--no-execute", str(script)], capture_output=True,
                             text=True, timeout=60)
        self.assertEqual(out.returncode, 0, msg=out.stderr)

    @unittest.skipIf(not (shutil.which("pwsh") or shutil.which("powershell")),
                     "needs PowerShell")
    def test_powershell_completes_commands_and_flags(self):
        # Loaded the way cli.md says, from the mud under test.
        probe = (
            f"& '{mudtest.MUD_BINARY}' completions powershell | Out-String | Invoke-Expression\n"
            "foreach ($line in @('mud bu', 'mud help exist', 'mud tree --w')) {\n"
            "  $found = TabExpansion2 -inputScript $line -cursorColumn $line.Length\n"
            "  ($found.CompletionMatches | ForEach-Object { $_.CompletionText }) -join ' '\n"
            "}\n"
        )
        shell = shutil.which("pwsh") or shutil.which("powershell")
        out = subprocess.run([shell, "-NoProfile", "-NonInteractive", "-Command", probe],
                             cwd=self.tmp, env=self.env(), capture_output=True, text=True,
                             timeout=120)
        self.assertEqual(out.returncode, 0, msg=out.stderr)
        self.assertEqual(out.stdout.split(), ["build", "existing-cmake", "--why"], msg=out.stdout)

    def test_an_unknown_shell_is_a_usage_error(self):
        for args in (("completions",), ("completions", "tcsh")):
            with self.subTest(args=args):
                res = self.mud(*args)
                self.assertExit(res, 2)
                self.assertErrorFormat(res, require_help=True)
