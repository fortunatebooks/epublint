"""Check an EPUB locally with EPUBLint. No Python dependencies."""
import ctypes as _c
from dataclasses import dataclass
import json as _json
import os as _os
from pathlib import Path as _Path
from threading import Lock as _Lock
import weakref as _weakref

__all__ = ["Result", "Validator", "validate"]


@dataclass(frozen=True)
class Result:
    """Status 0 has no errors, 1 has errors, 2 could not run. The report is ordinary JSON data."""

    status: int
    report: dict
    cache_hits: int

    __hash__ = None  # report is mutable JSON data

    @property
    def complete(self):
        """Whether the selected checks finished, or None with a pre-0.9 library."""
        return self.report.get("validation", {}).get("complete")

    @property
    def valid(self):
        """No errors found. Check complete as well before displaying a pass."""
        return self.status == 0

    @property
    def messages(self):
        return self.report["messages"]


class _Resource(_c.Structure):
    # c_char_p keeps a reference to immutable bytes. size includes embedded NULs.
    _fields_ = [("path", _c.c_char_p), ("data", _c.c_char_p), ("size", _c.c_size_t)]


_libraries = {}
_loader_lock = _Lock()


def _load(path):
    if path is None:
        folder = _Path(__file__).resolve().parent
        candidates = [folder / name for name in ("epublint.dll", "libepublint.dylib", "libepublint.so")]
        path = next((p for p in candidates if p.is_file()), None)
        if path is None:
            raise FileNotFoundError("Install the platform wheel or pass the native library to Validator().")
    resolved = _Path(path).resolve(strict=True)
    with _loader_lock:
        if resolved not in _libraries:
            _libraries[resolved] = _bind(_c.CDLL(str(resolved)))
        return _libraries[resolved]


def _bind(lib):
    ptr, text, uint, size = _c.c_void_p, _c.c_char_p, _c.c_uint32, _c.c_size_t

    def bind(name, result, *args):
        fn = getattr(lib, "epublint_" + name)
        fn.argtypes, fn.restype = args, result

    bind("abi_version", uint)
    if lib.epublint_abi_version() != 1:
        raise RuntimeError("This binding requires EPUBLint C ABI version 1")
    bind("version", text)
    bind("session_new", ptr)
    bind("session_free", None, ptr)
    bind("session_reset", None, ptr)
    bind("validate_file_ex", ptr, ptr, text, uint)
    bind("validate_bytes_ex", ptr, ptr, text, size, uint)
    bind("validate_directory", ptr, ptr, text, uint)
    bind("validate_resources", ptr, ptr, _c.POINTER(_Resource), size, uint)
    bind("json", text, ptr)
    bind("status", _c.c_int, ptr)
    bind("cache_hits", uint, ptr)
    bind("report_free", None, ptr)
    return lib


def _path(name):
    name = _os.fspath(name)
    if not isinstance(name, str):
        raise TypeError("Use a text path")
    raw = str.encode(name, "utf-8")
    if b"\0" in raw:
        raise ValueError("A path cannot contain NUL")
    return raw


def _bytes(value):
    if type(value) is bytes:
        return value
    # Snapshot mutable input before releasing the GIL, including bytes subclasses
    # whose Python length or contents might differ from the exported buffer.
    return memoryview(value).tobytes()


class Validator:
    """Reuse one session for successive edits. Use a separate instance per parallel task."""

    def __init__(self, library=None):
        lib = self._lib = _load(library)
        self.version = lib.epublint_version().decode("ascii")
        self._lock = _Lock()
        self._session = lib.epublint_session_new()
        if not self._session:
            raise MemoryError("Could not create an EPUBLint session")
        self._release = _weakref.finalize(self, lib.epublint_session_free, self._session)

    def __copy__(self):
        raise TypeError("Create a new Validator for a separate session")

    def __deepcopy__(self, memo):
        return self.__copy__()

    def _check_open(self):
        if not self._release.alive:
            raise RuntimeError("The EPUBLint session has been closed")

    def __enter__(self):
        self._check_open()
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        with self._lock:
            self._release()

    def reset(self):
        with self._lock:
            self._check_open()
            self._lib.epublint_session_reset(self._session)

    def _run(self, fn, *args, accessibility=False, dependencies=False, excerpts=False):
        if any(type(value) is not bool for value in (excerpts, accessibility, dependencies)):
            raise TypeError("excerpts, accessibility and dependencies must be booleans")
        flags = int(excerpts) | (accessibility << 1) | (dependencies << 2)
        lib = self._lib
        with self._lock:
            self._check_open()
            report = fn(self._session, *args, flags)
        if not report:
            raise RuntimeError("EPUBLint could not return a report")
        try:
            raw = lib.epublint_json(report)
            if raw is None:
                raise MemoryError("Could not serialize the EPUBLint report")
            return Result(lib.epublint_status(report), _json.loads(raw), lib.epublint_cache_hits(report))
        finally:
            lib.epublint_report_free(report)

    def validate(self, path, **options):
        """Check a file. Options are accessibility, dependencies and excerpts (all off by default)."""
        return self._run(self._lib.epublint_validate_file_ex, _path(path), **options)

    def validate_bytes(self, data, **options):
        """Check a complete EPUB archive in memory."""
        data = _bytes(data)
        return self._run(self._lib.epublint_validate_bytes_ex, data, len(data), **options)

    def validate_directory(self, path, **options):
        """Check an unpacked book. Validate the ZIP separately after export."""
        return self._run(self._lib.epublint_validate_directory, _path(path), **options)

    def validate_resources(self, resources, **options):
        """Check a mapping of relative EPUB names to bytes or UTF-8 text."""
        entries = []
        for name, value in resources.items():
            data = str.encode(value) if isinstance(value, str) else _bytes(value)
            entries.append(_Resource(_path(name), data, len(data)))
        array = (_Resource * len(entries))(*entries)
        return self._run(self._lib.epublint_validate_resources, array, len(entries), **options)


def validate(path, *, library=None, **options):
    """Check one file and release the session."""
    with Validator(library) as validator:
        return validator.validate(path, **options)
