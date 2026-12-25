#!/usr/bin/env python3
"""Build the distributable KorgAI zip (Windows installer + payload + docs)."""
from pathlib import Path
import shutil
import zipfile

ROOT = Path(__file__).resolve().parent.parent
VERSION = "0.1.42"
STAGE = ROOT / "dist" / "package" / f"korgai-v{VERSION}"

if STAGE.exists():
    shutil.rmtree(STAGE)
(STAGE / "KorgAI" / VERSION).mkdir(parents=True)
payload = ROOT / "dist" / "KorgAI" / VERSION
for name in ("AIInfo.lua", "AIOptions.lua", "SkirmishAI.dll", "libSkirmishAI.so"):
    src = payload / name
    if src.exists():
        shutil.copy2(src, STAGE / "KorgAI" / VERSION / name)

shutil.copy2(ROOT / "tools" / "Install.bat", STAGE / "Install.bat")
shutil.copy2(ROOT / "tools" / "install.ps1", STAGE / "install.ps1")
shutil.copy2(ROOT / "tools" / "install.sh", STAGE / "install.sh")
shutil.copy2(ROOT / "README.md", STAGE / "README.md")
if (ROOT / "tools" / "analyze_log.py").exists():
    (STAGE / "tools").mkdir(exist_ok=True)
    shutil.copy2(ROOT / "tools" / "analyze_log.py", STAGE / "tools" / "analyze_log.py")
if (ROOT / "LICENSE").exists():
    shutil.copy2(ROOT / "LICENSE", STAGE / "LICENSE")

out = ROOT / "dist" / f"korgai-v{VERSION}.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for path in sorted(STAGE.rglob("*")):
        if path.is_file():
            z.write(path, path.relative_to(STAGE.parent))
print(f"wrote {out} ({out.stat().st_size} bytes)")
