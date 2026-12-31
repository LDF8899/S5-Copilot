"""Exercise S5 Assistant 4.1.0's own allplg checks with 24 compatible plugins."""
from pathlib import Path
import sys

sdk = Path.cwd()
sys.path.insert(0, str(sdk / "tools"))
import test_all_plugins_qemu as suite

# Keep upstream positions for the flash UI and dualiso/shutoff checks.
replacement = {"spktr.s5p": "lc3curve.s5p", "lidareye.s5p": "aimic.s5p",
               "precheck.s5p": "logprobe.s5p"}
suite.ALL_PLUGINS = [replacement.get(p, p) for p in suite.ALL_PLUGINS]
if len(set(suite.ALL_PLUGINS)) != 24 or not set(replacement.values()).issubset(suite.ALL_PLUGINS):
    raise ValueError("Unexpected 4.1.0 test list")
for plugin in suite.ALL_PLUGINS:
    if not (sdk / "out/mods" / plugin).is_file():
        raise FileNotFoundError(plugin)
print("Co-load:", *suite.ALL_PLUGINS, flush=True)
suite.main("copilot410")

