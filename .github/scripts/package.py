"""Package a verified release from the checkout and the selected Windows executable."""
import base64
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile

version = os.environ["VERSION"]
if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
    raise ValueError("Invalid version")
tag = "v" + version
signed = os.environ["SIGN"].lower() == "true"
status = "Signed by SignPath Foundation" if signed else "Unsigned build"
base = "https://github.com/XDeeMaX/Clipfin"
head = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
out = Path("dist")
out.mkdir()
exe = out / "Clipfin.exe"
shutil.copyfile(sys.argv[1], exe)
guide = Path("docs/guide.html").read_text(encoding="utf8")
if f"Clipfin {version}" not in guide:
    raise ValueError("Update the version in docs/guide.html")

def embed(match):
    data = (Path("docs") / match[1]).read_bytes()
    return 'src="data:image/png;base64,' + base64.b64encode(data).decode() + '"'

guide = re.sub(r'src="([\w-]+\.png)"', embed, guide)
if guide.count("src=") != guide.count('src="data:image/png;base64,') or not guide.count("src="):
    raise ValueError("Offline images missing")
offline = out / "Clipfin-Quick-Guide.html"
offline.write_text(guide, encoding="utf8")
notice = Path("nvEncodeAPI.h").read_text(encoding="utf-8-sig").split("*/", 1)[0] + "*/"
readme = f"""Clipfin {version} for Windows 11 x64
{status}
Requires NVIDIA H.264 NVENC. Run Clipfin.exe and open the included guide for instructions.
Save your play and quit the old copy before updating.

GPL-3.0-only. See COPYING.txt for terms and warranty.
Source and build instructions are available at {base}/tree/{head}
ASIO headers use the GPLv3 option. See ASIO-LICENSE.txt.
ASIO is a trademark of Steinberg Media Technologies GmbH.
{notice}
"""
portable = out / "Clipfin-Windows-x64.zip"
with zipfile.ZipFile(portable, "w", zipfile.ZIP_DEFLATED) as z:
    for p in (exe, offline, Path("COPYING.txt")):
        z.write(p, "Clipfin/" + p.name)
    z.write("asio/LICENSE.txt", "Clipfin/ASIO-LICENSE.txt")
    z.writestr("Clipfin/README.txt", readme)
with zipfile.ZipFile(portable) as z:
    if z.testzip() or z.read("Clipfin/Clipfin.exe") != exe.read_bytes():
        raise ValueError("Portable archive mismatch")

source = out / "Clipfin-Source.zip"
subprocess.run(["git", "archive", "--format=zip", "--prefix=Clipfin-" + version + "/",
                "-o", str(source), head], check=True)
with zipfile.ZipFile(source) as z:
    if z.testzip() or z.comment.decode() != head or any(
        n.lower().endswith((".exe", ".mp4", ".wav", ".partial", ".pdb", ".env", ".log", "/agents.md"))
        for n in z.namelist()
    ):
        raise ValueError("Unexpected source archive contents")
sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in sorted(out.iterdir()))
(out / "SHA256SUMS.txt").write_text(sums, encoding="ascii", newline="\n")
Path("build/notes.md").write_text(f"""**{status}** · Windows 11 x64 with NVIDIA H.264 NVENC

[Download Clipfin.exe]({base}/releases/download/{tag}/Clipfin.exe) · [Code signing policy]({base}/blob/{head}/README.md#code-signing-policy)

Save any replay you want to keep and quit the running copy before updating.
The portable ZIP includes the guide and licenses. Source and SHA-256 checksums are attached.
""", encoding="utf8")
