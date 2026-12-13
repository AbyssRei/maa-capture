"""Linux mmap semantics only; no PipeWire, DMA-BUF, or capture library."""
import mmap
import os

page = mmap.PAGESIZE
fd = os.memfd_create("maa-capture-mapoffset-audit", os.MFD_CLOEXEC)
try:
    os.ftruncate(fd, page + 3)
    assert os.pwrite(fd, b"\x01\x02\x03", 0) == 3
    assert os.pwrite(fd, b"\x0b\x16\x21", page) == 3
    with mmap.mmap(fd, 3, flags=mmap.MAP_PRIVATE, prot=mmap.PROT_READ, offset=0) as at_zero:
        with mmap.mmap(fd, 3, flags=mmap.MAP_PRIVATE, prot=mmap.PROT_READ, offset=page) as at_page:
            assert at_zero[:] == b"\x01\x02\x03"
            assert at_page[:] == b"\x0b\x16\x21"
            print(f"page={page} mmap_zero={list(at_zero[:])} mmap_page={list(at_page[:])}")
finally:
    os.close(fd)
