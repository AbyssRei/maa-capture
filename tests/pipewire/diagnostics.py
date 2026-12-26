"""Byte-bounded diagnostics for seekable logs, never for protocol validation."""
import os


def marker(size):
    return f"\n[truncated; original={size} bytes]\n".encode()


def bounded_log(source, limit):
    size = source.seek(0, os.SEEK_END)
    source.seek(0)
    if size <= limit:
        return source.read(size)
    notice = marker(size)
    if limit < len(notice):
        return b""
    remaining = limit - len(notice)
    head = source.read(remaining // 2)
    source.seek(size - (remaining - len(head)))
    return head + notice + source.read(remaining - len(head))


def bounded_stream(source, limit):
    """Drain a pipeline even after reaching the cap so the command can finish."""
    head = source.read(limit // 2)
    tail = bytearray()
    size = len(head)
    while chunk := source.read(65536):
        size += len(chunk)
        tail.extend(chunk)
        del tail[:max(0, len(tail) - limit // 2)]
    if size <= limit:
        return head + tail
    notice = marker(size)
    return head + notice + tail[len(notice):]
