"""Fails if a mod file reads controller buttons directly (XInput, HID, the Steam lookup) and never goes through the game's actions (AGENTS.md rule 12).

XInput, HID readers and the game's Steam button lookup (exe+16c15e0 / 1696c20) are hidden or answered differently under Steam Input, so every pad control built on them
was dead for those players. Use common/game/actions.h first; direct readers may be added ON TOP of it, never alone. A file that uses `actions::` passes.
Usage: python tools/check_input.py
"""
import pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
BAD = re.compile(r"XInputGetState|XInputGetCapabilities|psinput::|ReadFile\(.*hid|HidD_|16c15e0|1696c20|kSteamRva|IGamepad|DirectInput", re.I)
SKIP = {"SpidyVR", "common/game/actions", "common/game/psinput", "build", "tests", "probe"}
bad = []
for path in ROOT.glob("*/src/**/*.cpp"):
    rel = path.relative_to(ROOT).as_posix()
    if any(x in rel for x in SKIP): continue
    text = path.read_text(encoding="utf-8", errors="ignore")
    if "actions::" in text: continue
    for n, line in enumerate(text.splitlines(), 1):
        if BAD.search(line) and not line.lstrip().startswith("//"):
            bad.append(f"{rel}:{n}: {line.strip()[:110]}"); break
print("\n".join(bad) if bad else "input check: OK")
sys.exit(1 if bad else 0)
