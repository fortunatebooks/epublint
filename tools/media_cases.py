"""Make the 18 checksum comparisons from the pinned W3C fixtures in docs/results-0.8.md."""
import argparse
from io import BytesIO
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZIP_DEFLATED

# One-based positions in w3c.paths, not filenames. Some tests share a media file.
CASES = (55, *range(86, 92), *range(93, 102), 103, 104)


def wrong_checksum(original):
    """Flip one bit in each CRC field for the largest member. Keep the payload intact."""
    data = bytearray(original)
    with ZipFile(BytesIO(original)) as archive:
        target = max(archive.infolist(), key=lambda item: item.file_size)
        if target.flag_bits & 8 or target.compress_type != ZIP_DEFLATED:
            raise ValueError("Expected a Deflate member with a CRC in its local header")
        if archive.testzip() is not None:
            raise ValueError("The original fixture failed its own ZIP integrity check")
        offset = archive.start_dir
        for member in archive.infolist():
            if member is target:
                break
            offset += 46 + sum(struct.unpack_from("<HHH", data, offset + 28))
        for field in (target.header_offset + 14, offset + 16):
            if struct.unpack_from("<I", data, field)[0] != target.CRC:
                raise ValueError("Unexpected ZIP header")
            struct.pack_into("<I", data, field, target.CRC ^ 1)
    with ZipFile(BytesIO(data)) as archive:
        if archive.testzip() != target.filename:
            raise ValueError("Expected an incorrect checksum for the selected resource")
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", type=Path, help="List produced by tools/pack.py for the W3C tests")
    parser.add_argument("output", type=Path, help="New directory for generated copies")
    args = parser.parse_args()
    paths = args.paths.read_text(encoding="utf8").splitlines()
    if len(paths) != 209:
        parser.error("Expected the pinned set of 209 W3C fixtures")
    dest = args.output.resolve()
    if dest.exists():
        parser.error("Choose a new output directory")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=dest.parent) as temp:
        staged = Path(temp) / "variants"
        staged.mkdir()
        for number in CASES:
            source = Path(paths[number - 1])
            with ZipFile(source) as archive:
                member = max(archive.infolist(), key=lambda item: item.file_size)
                if (member.file_size, member.CRC) not in {
                    (3485310, 851671374), (3522350, 2469754361), (9131982, 4024380846)
                }:
                    parser.error(f"Unexpected media in fixture {number}. Check the W3C revision and order.")
            (staged / f"{number}.epub").write_bytes(wrong_checksum(source.read_bytes()))
        staged.rename(dest)
    for number in CASES:
        print(Path(paths[number - 1]).resolve())
        print(dest / f"{number}.epub")


if __name__ == "__main__":
    main()
