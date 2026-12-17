"""Pack expanded test publications without repairing their contents."""
import argparse
from pathlib import Path
from zipfile import ZipFile, ZIP_STORED, ZIP_DEFLATED


def pack(root: Path, dest: Path):
    paths = sorted(p for p in root.rglob("*") if p.is_file() and not p.is_symlink())
    paths.sort(key=lambda p: p != root / "mimetype")
    with ZipFile(dest, "x") as z:
        for path in paths:
            name = path.relative_to(root).as_posix()
            z.write(path, name, ZIP_STORED if name == "mimetype" else ZIP_DEFLATED)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("source", type=Path)
    ap.add_argument("output", type=Path)
    args = ap.parse_args()
    args.output.mkdir(exist_ok=True, parents=True)
    for i, control in enumerate(sorted(args.source.rglob("META-INF/container.xml"))):
        dest = args.output / f"{i:04d}.epub"
        pack(control.parent.parent, dest)
        print(dest.resolve())


if __name__ == "__main__":
    main()
