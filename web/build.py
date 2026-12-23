"""Puts the converter, the compiled engine and Pyodide into one web page that works offline."""
import argparse
import base64
import gzip
import hashlib
import io
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from earthling import world  # noqa: E402
from earthling.__main__ import compile_engine, find_lcc  # noqa: E402

PYODIDE = "https://registry.npmjs.org/pyodide/-/pyodide-0.29.5.tgz"
SHA512 = "TkYrUv9m8QmfImADKRmpwZulL48E0uUaBSO+dvRQKyAJc0qh9gu7jn8btyHPh3NZm1r2IH2YrJhIr7Q2B9urAw=="
PYODIDE_FILES = "pyodide.js", "pyodide.asm.js", "pyodide.asm.wasm", "pyodide-lock.json", "python_stdlib.zip"


def pyodide(path):
    """Pyodide's files, unmodified. The download is kept at path."""
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(PYODIDE) as answer:
            path.write_bytes(answer.read())
    data = path.read_bytes()
    if base64.b64encode(hashlib.sha512(data).digest()).decode() != SHA512:
        raise RuntimeError(f"{path} is not the expected version of Pyodide; delete it to download it again")
    with tarfile.open(fileobj=io.BytesIO(data)) as archive:
        return {name: archive.extractfile("package/" + name).read() for name in PYODIDE_FILES}


def converter():
    """The package as a zip file, the same for the same sources."""
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as archive:
        for path in sorted((HERE.parent / "earthling").glob("*.py")):
            if path.name != "__main__.py":
                entry = zipfile.ZipInfo("earthling/" + path.name)
                archive.writestr(entry, path.read_bytes(), zipfile.ZIP_DEFLATED, 9)
    return out.getvalue()


def page(engine, pyodide_files):
    """The whole page. It holds the engine, so it needs no compiler, but nothing of the game."""
    parts = []
    for name, data in {**pyodide_files, "engine.gb": engine, "earthling.zip": converter()}.items():
        if not name.endswith(".zip"):
            data = gzip.compress(data, 9, mtime=0)
        parts.append(f'<script type="text/plain" data-part="{name}">{base64.b64encode(data).decode()}</script>')
    text = (HERE / "page.html").read_text("utf-8")
    for mark, value in (("@SHA1@", " or ".join(world.SUPPORTED)), ("@PARTS@", "\n".join(parts)),
                        ("@WORKER@", (HERE / "worker.js").read_text("utf-8"))):
        assert text.count(mark) == 1
        text = text.replace(mark, value)
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-o", "--output", default="build/earthling-builder.html")
    parser.add_argument("--gbdk", help="GBDK-2020 directory")
    args = parser.parse_args()
    output = Path(args.output)
    engine = compile_engine(find_lcc(args.gbdk), output.parent / "engine")
    text = page(engine, pyodide(output.parent / PYODIDE.rsplit("/", 1)[1]))
    output.write_text(text, "utf-8", newline="\n")
    print(f"wrote {output} ({len(text) / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()
