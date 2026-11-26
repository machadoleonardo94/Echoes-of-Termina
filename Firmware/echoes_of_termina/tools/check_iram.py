"""IRAM guard — fail the build before the linker does.

The ESP32 has 128 KB of IRAM (0x40080000..0x400A0000) and this image sits within
a few hundred bytes of it. When growth finally overflows, the link fails with
"region `iram0_0_seg' overflowed" and no indication of what grew. This hook runs
after every link and reports the headroom, so the commit that spends it is the
commit that shows it.

Reads the ELF section headers directly: no toolchain lookup, works from any env.

Exit codes:
    0  enough headroom (or the check itself could not run — never break a build)
    1  fewer than IRAM_FAIL_FREE bytes left

Wired from platformio.ini:  extra_scripts = post:tools/check_iram.py
"""
import struct
import sys

IRAM_BASE = 0x40080000
IRAM_SIZE = 128 * 1024
IRAM_END = IRAM_BASE + IRAM_SIZE

WARN_FREE = 1024   # below this, print a one-line warning
FAIL_FREE = 128    # below this, fail: the next change will not link


def iram_usage(path):
    """Returns (used_bytes, sections) or None when the file is not a 32-bit ELF."""
    with open(path, "rb") as f:
        data = f.read()

    if len(data) < 52 or data[:4] != b"\x7fELF":
        return None
    if data[4] != 1:  # ELFCLASS32
        return None

    shoff = struct.unpack_from("<I", data, 0x20)[0]
    shentsize = struct.unpack_from("<H", data, 0x2E)[0]
    shnum = struct.unpack_from("<H", data, 0x30)[0]
    if shoff == 0 or shnum == 0 or shentsize < 40:
        return None

    low = None
    high = None
    sections = []
    for i in range(shnum):
        off = shoff + i * shentsize
        if off + 40 > len(data):
            break
        _name, _type, _flags, addr, _offset, size = struct.unpack_from("<IIIIII", data, off)
        if size == 0:
            continue
        if IRAM_BASE <= addr < IRAM_END:
            end = addr + size
            low = addr if low is None else min(low, addr)
            high = end if high is None else max(high, end)
            sections.append((addr, size))

    if low is None:
        return None
    return (high - IRAM_BASE), sections


def check(target, source, env):
    elf = str(target[0])
    name = env.get("PIOENV", "?")
    try:
        result = iram_usage(elf)
    except Exception as exc:  # never let the guard break a build
        print("[iram] check skipped: %s" % exc)
        return 0

    if result is None:
        print("[iram] check skipped: unrecognised ELF (%s)" % elf)
        return 0

    used, _sections = result
    free = IRAM_END - IRAM_BASE - used
    pct = used * 100.0 / IRAM_SIZE
    print("[iram] %-14s used %7d of %d B (%.1f%%), free %d B" % (name, used, IRAM_SIZE, pct, free))

    if free < FAIL_FREE:
        print("[iram] ERROR: %d B of IRAM left. Any further IRAM_ATTR/ISR code will "
              "overflow iram0_0_seg. See docs/telemetry-logging.md section 2.1." % free)
        return 1
    if free < WARN_FREE:
        print("[iram] WARNING: only %d B of IRAM left (%.1f%% used)." % (free, pct))
    return 0


def _from_scons():
    Import("env")  # noqa: F821  (SCons injects this)
    env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", check)


def _from_cli():
    if len(sys.argv) < 2:
        print("usage: python tools/check_iram.py <firmware.elf>")
        return 0
    return 0 if check([sys.argv[1]], [], {}) == 0 else 1


try:
    _from_scons()
except NameError:          # imported from the command line, not by SCons
    sys.exit(_from_cli())
