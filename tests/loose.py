"""In-memory names and synthetic directory fixtures for the editor ABI."""
import ctypes as c


class Entry(c.Structure):
    _fields_ = [("name", c.c_char_p), ("data", c.c_char_p), ("size", c.c_size_t)]


def as_bytes(value):
    return value if isinstance(value, bytes) else value.encode()


def sources(data):
    rows = [(as_bytes(name), as_bytes(value)) for name, value in data.items()]
    return (Entry * len(rows))(*[Entry(name, value, len(value)) for name, value in rows])


def write(folder, data):
    for name, value in data.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(as_bytes(value))
