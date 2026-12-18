"""Prepare a separate EPUBCheck comparison from local copies of three public repositories."""
import argparse
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory

from pack import pack


def inputs(daisy, pipeline, readium, output):
    for index, manifest in enumerate(sorted((daisy / "content").rglob("META-INF/container.xml"))):
        path = output / f"daisy-{index:02}.epub"
        pack(manifest.parent.parent, path)
        yield path
    for root in (pipeline, readium):
        # Use the published archives as-is, including any packaging problems.
        yield from sorted(p for p in root.rglob("*.epub") if p.is_file() and not p.is_symlink())


def unique(paths):
    seen = set()
    for path in paths:
        digest = sha256()
        with path.open("rb") as stream:
            for block in iter(lambda: stream.read(65536), b""):
                digest.update(block)
        key = digest.digest()
        if key not in seen:
            seen.add(key)
            yield path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("daisy", "pipeline", "readium", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    if not (args.daisy / "content").is_dir() or not all(p.is_dir() for p in (args.pipeline, args.readium)):
        parser.error("Supply the three source directories in the order shown in docs/results-0.7.md")
    # Don't accidentally count our own output as input.
    out = args.output.resolve()
    if any(out.is_relative_to(root.resolve()) for root in (args.daisy, args.pipeline, args.readium)):
        parser.error("Choose an output directory outside the three repositories")
    if out.exists():
        parser.error("Choose a new output directory")
    out.parent.mkdir(parents=True, exist_ok=True)
    # A wrong checkout or an interrupted pack should leave the output name reusable.
    with TemporaryDirectory(dir=out.parent) as temp:
        staging = Path(temp) / "books"
        staging.mkdir()
        paths = list(inputs(args.daisy, args.pipeline, args.readium, staging))
        result = list(unique(paths))
        if len(paths) != 58 or len(result) != 47:
            parser.error(f"Expected 58 files and 47 distinct archives. Found {len(paths)} and {len(result)}. "
                         "Check the three source revisions and use clean copies.")
        staging.rename(out)
    for path in result:
        print((out / path.name if path.parent == staging else path).resolve())


if __name__ == "__main__":
    main()
