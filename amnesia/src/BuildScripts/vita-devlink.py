#!/usr/bin/env python3
"""Local companion for the Amnesia Vita diagnostics build.

The Vita always initiates the TCP connection.  The wire command set is fixed to
telemetry/log reception, one-shot screenshots, same-build restart, and a single
bounded update package, plus validated relative developer map loads and
one-shot view placement. There is deliberately no continuous input injection,
arbitrary remote path, or shell command.
"""

from __future__ import annotations

import argparse
import base64
import binascii
import hashlib
import ipaddress
import io
import json
import math
import os
from pathlib import Path, PurePosixPath
import re
import select
import socket
import struct
import sys
import tarfile
import tempfile
import time
import zipfile
import zlib


PROTOCOL = "HPL2-VITA-DEVLINK/1"
TITLE_ID = "AMNE00001"
DEFAULT_HOST = "0.0.0.0"
DEFAULT_PORT = 27312
MAX_LINE = 4096
MAX_UPDATE_BYTES = 64 * 1024 * 1024
MAX_UPDATE_FILES = 1024
MAX_ENTRY_BYTES = 32 * 1024 * 1024
MAX_SCREENSHOT_BYTES = 8 * 1024 * 1024
MAX_TOKEN_BYTES = 256
MAX_BUILD_ID_BYTES = 160
SOCKET_IO_TIMEOUT = 15.0
UPDATE_IO_TIMEOUT = 180.0
MAX_PATH_DEPTH = 20
MAX_TELEMETRY_LOG_BYTES = 16 * 1024 * 1024
MAX_LIVE_LOG_BYTES = 64 * 1024 * 1024
SCREENSHOT_WIDTH = 480
SCREENSHOT_HEIGHT = 272
SCREENSHOT_RGB_BYTES = SCREENSHOT_WIDTH * SCREENSHOT_HEIGHT * 3
VIEW_NUMBER = re.compile(
    r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?\Z"
)
MAX_VIEW_POSITION = 10000.0
MAX_VIEW_YAW_OR_ROLL = 12.566371
MAX_VIEW_PITCH = 1.221731
MIN_VIEW_FOV = 0.1
MAX_VIEW_FOV = 3.0
DEPLOY_CONFIRMATION_WARNING = (
    "Real Vita deploy requires confirming SceShell's prompt to close Amnesia "
    "and open the Dev Updater."
)
APPLY_ACCEPTED_NOTICE = (
    "ACCEPTED APPLY means only that Amnesia accepted the launch request; it "
    "does not mean the updater opened or the update was installed."
)

# GPL-3.0-compatible VitaShell fake-package header template. VitaShell creates
# sce_sys/package/head.bin from this template before calling Promoter Utility.
# Source: TheOfficialFloW/VitaShell resources/head.bin (1,072 bytes), SHA-256
# cbb88299319048e19115a1fc9c76b04e33745291749de0e08963b9b425623f45.
HEAD_BIN_TEMPLATE_B64 = """
f1BLRwAAAAEAAAKAAAAACwAAAZAAAAADAAAAAAABkAAAAAAAAAAKkAAAAAAAAAMQAAAAAAAAAAAA
AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAApomUOBny3QWHlLC2f8kwdtwv
IvIlQMbflMu3ePiiVJWM5v10gQz3nUeyhmA8LgC7ogdZUeeVpO2DUDW8ZWP+cIurDElznaPJH3RI
InCT/OlAynSXuvHeHKpnt0F41xVof2V4dAAAAAEAAABAAAABgAAAAQAAAAQQAAAAAAAADeAAAAAA
wAAAAgAABCAAAAAAAAAAAAAAAAAAAAAAAAAAAP////////////////////8KosshizcGLT4F+hFy
coiFyXsDmaBwnPjPnUEB1hef01d5Z/m2+FY9yvyhmOLHz9YuG9Ybvm/Bkr7gs8LlZVpF2Yi0l14W
MT2iPhau1LfVNuOsgI8Y/q0ahSDO7tpdt5VGNMxJUgn266UK5Xy1f69vTAaM5NhaA6+STpVbvODC
rP8SlTGSrQboFyyx3Dakw5viPivsZVPrWIRJCQv0xrQCcPNkWHUUAPhoiEZ+XLy+i1+s4OSm9Xfd
2eWvBfBdriJ/tNEcf8w+mFW5adLSEFVFSzyVcLfD2/4jr80notOsjBEJv/ayAWIJwdr9p0epSPRG
Jgbydk3+bz8QsBwa3nOLFHM8ObbGG6FlmbgzrLgWtOal7AILW3Aj6yQa94zaVZbdSxyFg0kBsjm8
MTvo8VpJzM8PhV9UeegxjVcbscKTh+LmVs+SUfxJlM21BBsER/e00mcxVPCtOtQljO3pmxL8Rxz8
boEpizmru/A1AIeIhwAAAAEAAAAEAAAAAgAAAAIAAAAEAAAAFQAAAAMAAAAEAAAADgAAAAQAAAAI
AAAAAAABkAAAAAAFAAAABBlnAQAAAAAIAAAACAAAAAAAAAAAAAAACQAAAAgAAAAAACQAAAAAAA0A
AAAoAAAAAAAAALAakgcEYQydFFWOF3S2RNJck/PBWA+RIi/9tEKqZPyK0AAAAA8AAABIAAAFkAAA
AyAAAAAAAAAAAAAAAAABAQEBAAAAAAAAAAAAAAAAAAAAAL6aByYakdY1k81Z9BMjNAVbxPXDMfP5
8X7bf1MPGgp5AAAAEAAAADgAAAowAAAAYMIAAAAAAAABAAAAAAAAAADDKqD3OkGEfLhmQ3vKzWhe
RKvZhclrrTOpvIjGdcUjngAAABEAAAAoAXIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA
AAAAAAAAAHr+9Xkwr3bgRvx13whOuEU9T8v0PZv6X2GZat6cLhqcGRUQHXHmwFqEPSDorh4ccZTu
vHNNLEa/PPNbMDrDGCD//////////////////////////////////////////w==
"""


def safe_package_path(name: str) -> str:
    if (
        not name
        or "\\" in name
        or ":" in name
        or any(ord(c) < 0x20 or ord(c) > 0x7E for c in name)
    ):
        raise ValueError(f"unsafe VPK path: {name!r}")
    path = PurePosixPath(name)
    if path.is_absolute() or not path.parts or any(part in ("", ".", "..") for part in path.parts):
        raise ValueError(f"unsafe VPK path: {name!r}")
    normalized = str(path)
    if len(normalized.encode("utf-8")) > 180:
        raise ValueError(f"VPK path is too long: {name!r}")
    if len(path.parts) > MAX_PATH_DEPTH:
        raise ValueError(f"VPK path is nested too deeply: {name!r}")
    return normalized


def add_package_file_path(name: str, paths: set[str]) -> None:
    """Mirror the updater's case-insensitive path/collision checks."""
    canonical = name.lower()
    if canonical in paths:
        raise ValueError(f"duplicate or case-colliding VPK entry: {name}")
    parts = canonical.split("/")
    for index in range(1, len(parts)):
        if "/".join(parts[:index]) in paths:
            raise ValueError(f"VPK file/directory path collision: {name}")
    prefix = canonical + "/"
    if any(existing.startswith(prefix) for existing in paths):
        raise ValueError(f"VPK file/directory path collision: {name}")
    paths.add(canonical)


def safe_relative_map_path(name: str) -> str:
    if (
        not name
        or len(name) < 5
        or len(name.encode("ascii", "strict")) > 240
        or name.startswith("/")
        or not name.lower().endswith(".map")
        or "\\" in name
        or ":" in name
        or any(ord(character) < 0x20 or ord(character) > 0x7E for character in name)
    ):
        raise ValueError("map path must be a relative ASCII .map path")
    if any(component in ("", ".", "..") for component in name.split("/")):
        raise ValueError("map path contains an empty, dot, or parent component")
    return name


def safe_setview_arguments(arguments: str) -> str:
    if not arguments or any(
        character != " " and (ord(character) < 0x21 or ord(character) > 0x7E)
        for character in arguments
    ):
        raise ValueError("view values must use printable ASCII and spaces")
    tokens = arguments.split(" ")
    tokens = [token for token in tokens if token]
    if len(tokens) not in (5, 7):
        raise ValueError("setview needs x y z yaw pitch, optionally roll fov")
    if any(len(token) > 32 or VIEW_NUMBER.fullmatch(token) is None for token in tokens):
        raise ValueError("view values must be finite decimal numbers")
    values = [float(token) for token in tokens]
    if not all(math.isfinite(value) for value in values):
        raise ValueError("view values must be finite decimal numbers")
    if any(abs(value) > MAX_VIEW_POSITION for value in values[:3]):
        raise ValueError("view position is outside the allowed range")
    if abs(values[3]) > MAX_VIEW_YAW_OR_ROLL:
        raise ValueError("view yaw is outside the allowed range")
    if abs(values[4]) > MAX_VIEW_PITCH:
        raise ValueError("view pitch is outside the allowed range")
    if len(values) == 7 and (
        abs(values[5]) > MAX_VIEW_YAW_OR_ROLL
        or not MIN_VIEW_FOV <= values[6] <= MAX_VIEW_FOV
    ):
        raise ValueError("view roll or FOV is outside the allowed range")
    return " ".join(format(value, ".9g") for value in values)


def physics_wire_command(argument: str) -> str:
    """Return a canonical diagnostics-only Newton cadence command."""
    if argument not in ("30", "60"):
        raise ValueError("physics cadence must be 30 or 60")
    return f"PHYSICS {argument}"


def vsync_wire_command(argument: str) -> str:
    """Return a canonical diagnostics-only display-callback wait command."""
    if argument not in ("on", "off"):
        raise ValueError("VSync callback wait must be on or off")
    return f"VSYNC {argument.upper()}"


def framecap_wire_command(argument: str) -> str:
    """Return a canonical diagnostics-only 30 FPS render-cap command."""
    if argument not in ("on", "off"):
        raise ValueError("frame cap must be on or off")
    return f"FRAMECAP {argument.upper()}"


def render_ab_wire_command(feature: str, argument: str) -> str:
    """Return one canonical diagnostics-only renderer A/B command."""
    wire_features = {
        "translucent": "TRANSLUCENT",
        "gui": "GUI",
        "directlight": "DIRECTLIGHT",
        "lightmath": "LIGHTMATH",
        "lod": "LOD",
        "compositegamma": "COMPOSITEGAMMA",
        "compositeprobe": "COMPOSITEPROBE",
    }
    if feature not in wire_features:
        raise ValueError("unsupported renderer A/B feature")
    if argument not in ("on", "off"):
        raise ValueError("renderer A/B state must be on or off")
    return f"{wire_features[feature]} {argument.upper()}"


def telemetry_newton_hz(metrics: dict[str, object]) -> int:
    """Validate the cadence label while accepting legacy 60 Hz telemetry."""
    value = metrics.get("newton_hz", 60)
    if isinstance(value, bool) or not isinstance(value, int) or value not in (30, 60):
        raise ValueError("telemetry Newton cadence must be 30 or 60 Hz")
    return value


def png_chunk(chunk_type: bytes, data: bytes) -> bytes:
    checksum = binascii.crc32(chunk_type)
    checksum = binascii.crc32(data, checksum) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", checksum)


def rgb8_to_png(width: int, height: int, pixels: bytes) -> bytes:
    stride = width * 3
    if width <= 0 or height <= 0 or len(pixels) != stride * height:
        raise ValueError("RGB screenshot dimensions do not match its payload")
    scanlines = bytearray((stride + 1) * height)
    for row in range(height):
        output_start = row * (stride + 1)
        input_start = row * stride
        scanlines[output_start] = 0
        scanlines[output_start + 1 : output_start + 1 + stride] = pixels[
            input_start : input_start + stride
        ]
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", header)
        + png_chunk(b"IDAT", zlib.compress(bytes(scanlines), level=6))
        + png_chunk(b"IEND", b"")
    )


def parse_sfo(data: bytes) -> dict[str, bytes]:
    if len(data) < 20:
        raise ValueError("param.sfo is truncated")
    magic, _version, key_offset, data_offset, count = struct.unpack_from("<4s4I", data, 0)
    if magic != b"\x00PSF" or count > 256 or 20 + count * 16 > len(data):
        raise ValueError("param.sfo header is invalid")
    if not (20 + count * 16 <= key_offset <= data_offset <= len(data)):
        raise ValueError("param.sfo table offsets are invalid")
    values: dict[str, bytes] = {}
    for index in range(count):
        key_rel, _fmt, length, maximum, value_rel = struct.unpack_from(
            "<HHIII", data, 20 + index * 16
        )
        key_start = key_offset + key_rel
        if key_start >= data_offset:
            raise ValueError("param.sfo key offset is invalid")
        key_end = data.find(b"\0", key_start, data_offset)
        if key_end < 0 or length > maximum:
            raise ValueError("param.sfo entry is invalid")
        value_start = data_offset + value_rel
        value_end = value_start + length
        if value_start < data_offset or value_end > len(data):
            raise ValueError("param.sfo value offset is invalid")
        key = data[key_start:key_end].decode("ascii", "strict")
        if key in values:
            raise ValueError(f"duplicate param.sfo key: {key}")
        values[key] = data[value_start:value_end].rstrip(b"\0")
    return values


def fpkg_hmac(data: bytes) -> bytes:
    digest = hashlib.sha1(data).digest()
    block = bytearray(64)
    block[0:8] = digest[4:12]
    block[8:16] = digest[4:12]
    block[16:20] = digest[12:16]
    block[20] = digest[16]
    block[21:24] = digest[1:4]
    block[24:32] = block[16:24]
    return hashlib.sha1(block).digest()[:16]


def make_head_bin(title_id: str, content_id: str) -> bytes:
    head = bytearray(base64.b64decode(HEAD_BIN_TEMPLATE_B64))
    if len(head) != 1072 or hashlib.sha256(head).hexdigest() != (
        "cbb88299319048e19115a1fc9c76b04e33745291749de0e08963b9b425623f45"
    ):
        raise RuntimeError("embedded head.bin template integrity failure")
    full_id = f"EP9000-{title_id}_00-0000000000000000"
    identifier = (content_id or full_id).encode("ascii", "strict")
    if len(identifier) >= 48:
        raise ValueError("CONTENT_ID is too long")
    head[0x30:0x60] = identifier.ljust(48, b"\0")

    header_len = struct.unpack_from(">I", head, 0xD0)[0]
    if header_len + 16 > len(head):
        raise ValueError("head.bin header HMAC range is invalid")
    head[header_len : header_len + 16] = fpkg_hmac(head[:header_len])

    info_offset = struct.unpack_from(">I", head, 0x08)[0]
    info_len = struct.unpack_from(">I", head, 0x10)[0]
    info_output = struct.unpack_from(">I", head, 0xD4)[0]
    if info_len < 64 or info_offset + info_len - 64 > len(head) or info_output + 16 > len(head):
        raise ValueError("head.bin info HMAC range is invalid")
    head[info_output : info_output + 16] = fpkg_hmac(
        head[info_offset : info_offset + info_len - 64]
    )

    everything_len = struct.unpack_from(">I", head, 0xE8)[0]
    if everything_len + 16 > len(head):
        raise ValueError("head.bin final HMAC range is invalid")
    head[everything_len : everything_len + 16] = fpkg_hmac(head[:everything_len])
    return bytes(head)


def normalized_tar_info(name: str, size: int) -> tarfile.TarInfo:
    info = tarfile.TarInfo(name)
    info.size = size
    info.mode = 0o644
    info.uid = info.gid = 0
    info.uname = info.gname = ""
    info.mtime = 0
    info.type = tarfile.REGTYPE
    return info


def prepare_update(vpk: Path, output: Path) -> tuple[int, int]:
    if not vpk.is_file():
        raise ValueError(f"VPK does not exist: {vpk}")
    if vpk.resolve() == output.resolve():
        raise ValueError("the prepared update path must differ from the input VPK")
    if vpk.stat().st_size > MAX_UPDATE_BYTES:
        raise ValueError("VPK file exceeds the devlink limit")
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary_fd, temporary_name = tempfile.mkstemp(
        prefix=f".{output.name}.", suffix=".part", dir=output.parent
    )
    os.close(temporary_fd)
    temporary = Path(temporary_name)

    try:
        with zipfile.ZipFile(vpk, "r") as archive:
            archive_entries = archive.infolist()
            if len(archive_entries) > MAX_UPDATE_FILES * 2:
                raise ValueError("VPK contains too many directory or file records")
            entries: list[tuple[str, zipfile.ZipInfo]] = []
            package_paths: set[str] = set()
            total = 0
            param_sfo: bytes | None = None
            has_eboot = False
            has_head_bin = False
            for entry in archive_entries:
                original_name = getattr(entry, "orig_filename", entry.filename)
                if original_name != entry.filename:
                    raise ValueError(f"VPK entry contains a hidden NUL: {original_name!r}")
                name = safe_package_path(original_name.rstrip("/"))
                if entry.is_dir():
                    continue
                if entry.flag_bits & 0x1:
                    raise ValueError(f"encrypted VPK entry rejected: {name}")
                mode = (entry.external_attr >> 16) & 0xFFFF
                file_type = mode & 0o170000
                if file_type not in (0, 0o100000):
                    raise ValueError(f"non-regular VPK entry rejected: {name}")
                add_package_file_path(name, package_paths)
                if len(package_paths) > MAX_UPDATE_FILES or entry.file_size > MAX_ENTRY_BYTES:
                    raise ValueError("VPK entry count or size exceeds the devlink limit")
                total += entry.file_size
                if total > MAX_UPDATE_BYTES - 2 * 1024 * 1024:
                    raise ValueError("VPK payload exceeds the devlink limit")
                if name.lower() == "sce_sys/package/head.bin":
                    if name != "sce_sys/package/head.bin":
                        raise ValueError("head.bin uses incorrect path casing")
                    has_head_bin = True
                    continue
                if name == "sce_sys/param.sfo":
                    param_sfo = archive.read(entry)
                    if len(param_sfo) != entry.file_size:
                        raise ValueError("param.sfo size mismatch")
                if name == "eboot.bin":
                    has_eboot = True
                entries.append((name, entry))
            if not has_head_bin:
                add_package_file_path("sce_sys/package/head.bin", package_paths)
                if len(package_paths) > MAX_UPDATE_FILES:
                    raise ValueError("VPK entry count exceeds the devlink limit")
            if param_sfo is None or not has_eboot:
                raise ValueError("VPK is missing eboot.bin or sce_sys/param.sfo")
            sfo = parse_sfo(param_sfo)
            title_id = sfo.get("TITLE_ID", b"").decode("ascii", "strict")
            if title_id != TITLE_ID:
                raise ValueError(f"refusing VPK for TITLE_ID {title_id!r}")
            content_id = sfo.get("CONTENT_ID", b"").decode("ascii", "strict")
            head_bin = make_head_bin(title_id, content_id)

            with temporary.open("wb") as raw, tarfile.open(
                fileobj=raw, mode="w", format=tarfile.USTAR_FORMAT
            ) as tar:
                for name, entry in sorted(entries, key=lambda item: item[0]):
                    with archive.open(entry, "r") as source:
                        tar.addfile(normalized_tar_info(name, entry.file_size), source)
                tar.addfile(
                    normalized_tar_info("sce_sys/package/head.bin", len(head_bin)),
                    io.BytesIO(head_bin),
                )
            raw_size = temporary.stat().st_size
            if raw_size <= 0 or raw_size > MAX_UPDATE_BYTES:
                raise ValueError("prepared update exceeds the devlink limit")
            os.replace(temporary, output)
    except Exception:
        temporary.unlink(missing_ok=True)
        raise

    crc = 0
    with output.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            crc = binascii.crc32(chunk, crc)
    return output.stat().st_size, crc & 0xFFFFFFFF


class SocketReader:
    def __init__(self, sock: socket.socket):
        self.sock = sock
        self.buffer = bytearray()

    def line(self) -> str:
        while True:
            newline = self.buffer.find(b"\n")
            if newline >= 0:
                raw = bytes(self.buffer[:newline])
                del self.buffer[: newline + 1]
                if len(raw) > MAX_LINE:
                    raise ValueError("protocol line exceeds limit")
                return raw.rstrip(b"\r").decode("utf-8", "strict")
            if len(self.buffer) > MAX_LINE:
                raise ValueError("protocol line exceeds limit")
            chunk = self.sock.recv(4096)
            if not chunk:
                raise EOFError("Vita disconnected")
            self.buffer.extend(chunk)

    def exact(self, size: int) -> bytes:
        if size < 0:
            raise ValueError("negative protocol payload")
        while len(self.buffer) < size:
            chunk = self.sock.recv(min(65536, size - len(self.buffer)))
            if not chunk:
                raise EOFError("Vita disconnected during payload")
            self.buffer.extend(chunk)
        data = bytes(self.buffer[:size])
        del self.buffer[:size]
        return data


class Session:
    def __init__(self, sock: socket.socket, reader: SocketReader, output: Path):
        self.sock = sock
        self.reader = reader
        self.output = output
        self.output.mkdir(parents=True, exist_ok=True)
        self.telemetry_path = output / "telemetry.jsonl"
        self.log_path = output / "hpl-live.log"
        self.last_telemetry: dict[str, object] | None = None
        self.pending_screenshot_ids: set[int] = set()
        self.screenshot_counter = max(
            (
                int(path.stem.removeprefix("screenshot-"))
                for path in output.glob("screenshot-*.png")
                if path.stem.removeprefix("screenshot-").isdigit()
            ),
            default=0,
        )

    def send_line(self, line: str) -> None:
        encoded = (line + "\n").encode("ascii", "strict")
        if len(encoded) > MAX_LINE:
            raise ValueError("outgoing command exceeds limit")
        self.sock.sendall(encoded)

    def receive_one(self) -> str:
        line = self.reader.line()
        if line.startswith("UPDATERLOG "):
            size_text = line[len("UPDATERLOG ") :]
            if not size_text.isascii() or not size_text.isdigit():
                raise ValueError("invalid updater log header")
            size = int(size_text, 10)
            if not (0 <= size <= 1024 * 1024):
                raise ValueError("updater log exceeds limit")
            data = self.reader.exact(size)
            (self.output / "updater-live.log").write_bytes(data)
            print(f"received updater log ({size} bytes)", flush=True)
            return "UPDATERLOG"
        if line.startswith("TELEMETRY "):
            def reject_non_finite(value: str) -> object:
                raise ValueError(f"non-finite telemetry number: {value}")

            metrics = json.loads(
                line[len("TELEMETRY ") :], parse_constant=reject_non_finite
            )
            if not isinstance(metrics, dict):
                raise ValueError("telemetry payload is not an object")
            display_metrics: dict[str, float] = {}
            for key in (
                "fps",
                "frame_ms",
                "average_fps",
                "one_percent_low_fps",
                "gxm_arena_wait_ms",
                "gxm_display_queue_wait_ms",
            ):
                value = metrics.get(key, 0)
                if isinstance(value, bool) or not isinstance(value, (int, float)):
                    raise ValueError(f"telemetry field {key!r} is not numeric")
                numeric = float(value)
                if not math.isfinite(numeric):
                    raise ValueError(f"telemetry field {key!r} is not finite")
                display_metrics[key] = numeric
            cpu = metrics.get("cpu", [])
            if not isinstance(cpu, list) or len(cpu) > 16:
                raise ValueError("telemetry CPU payload is invalid")
            if any(
                isinstance(value, bool)
                or not isinstance(value, (int, float))
                or not math.isfinite(float(value))
                for value in cpu
            ):
                raise ValueError("telemetry CPU value is invalid")
            newton_hz = telemetry_newton_hz(metrics)
            self.last_telemetry = metrics
            telemetry_line = (
                json.dumps(metrics, allow_nan=False, sort_keys=True) + "\n"
            ).encode("utf-8")
            self.append_bounded(
                self.telemetry_path, telemetry_line, MAX_TELEMETRY_LOG_BYTES
            )
            print(
                f"telemetry: {display_metrics['fps']:.1f} FPS, "
                f"{display_metrics['frame_ms']:.1f} ms, "
                f"avg {display_metrics['average_fps']:.1f}, "
                f"1% {display_metrics['one_percent_low_fps']:.1f}, "
                f"GXM wait {display_metrics['gxm_arena_wait_ms']:.1f}/"
                f"{display_metrics['gxm_display_queue_wait_ms']:.1f} ms, "
                f"Newton {newton_hz} Hz, CPU {cpu}, "
                f"map {metrics.get('map') or '<menu>'}",
                flush=True,
            )
            return "TELEMETRY"
        if line.startswith("LOG "):
            size_text = line[4:]
            if not size_text.isascii() or not size_text.isdigit():
                raise ValueError("invalid log chunk header")
            size = int(size_text, 10)
            if not (0 <= size <= 8192):
                raise ValueError("log chunk exceeds limit")
            data = self.reader.exact(size)
            self.append_bounded(self.log_path, data, MAX_LIVE_LOG_BYTES)
            return "LOG"
        if line.startswith("SCREENSHOT_RGB "):
            fields = line.split()
            if len(fields) != 6:
                raise ValueError("invalid RGB screenshot header")
            if (
                any(
                    not field.isascii() or not field.isdigit()
                    for field in fields[1:5]
                )
                or len(fields[5]) != 8
                or any(
                    character not in "0123456789abcdefABCDEF"
                    for character in fields[5]
                )
            ):
                raise ValueError("invalid RGB screenshot header")
            request_id, width, height, size = (
                int(field, 10) for field in fields[1:5]
            )
            expected_crc = int(fields[5], 16)
            if not (0 <= request_id <= 0xFFFFFFFF):
                raise ValueError("screenshot request ID exceeds limit")
            if request_id not in self.pending_screenshot_ids:
                raise ValueError("unsolicited or repeated screenshot payload")
            if (
                width != SCREENSHOT_WIDTH
                or height != SCREENSHOT_HEIGHT
                or size != SCREENSHOT_RGB_BYTES
            ):
                raise ValueError("RGB screenshot dimensions or size are invalid")
            data = self.reader.exact(size)
            actual_crc = binascii.crc32(data) & 0xFFFFFFFF
            if actual_crc != expected_crc:
                raise ValueError("screenshot CRC mismatch")
            png = rgb8_to_png(width, height, data)
            if len(png) > MAX_SCREENSHOT_BYTES:
                raise ValueError("encoded screenshot exceeds limit")
            path = self.output / f"screenshot-{request_id:06d}.png"
            temporary = path.with_suffix(".png.part")
            temporary.write_bytes(png)
            os.replace(temporary, path)
            self.pending_screenshot_ids.remove(request_id)
            print(f"screenshot: {path}", flush=True)
            return "SCREENSHOT_RGB"
        if line.startswith("SCREENSHOT "):
            fields = line.split()
            if len(fields) != 4:
                raise ValueError("invalid screenshot header")
            if (
                not fields[1].isascii()
                or not fields[1].isdigit()
                or not fields[2].isascii()
                or not fields[2].isdigit()
                or len(fields[3]) != 8
                or any(character not in "0123456789abcdefABCDEF" for character in fields[3])
            ):
                raise ValueError("invalid screenshot header")
            request_id = int(fields[1], 10)
            size = int(fields[2], 10)
            expected_crc = int(fields[3], 16)
            if not (0 <= request_id <= 0xFFFFFFFF):
                raise ValueError("screenshot request ID exceeds limit")
            if request_id not in self.pending_screenshot_ids:
                raise ValueError("unsolicited or repeated screenshot payload")
            if not (0 < size <= MAX_SCREENSHOT_BYTES):
                raise ValueError("screenshot exceeds limit")
            data = self.reader.exact(size)
            actual_crc = binascii.crc32(data) & 0xFFFFFFFF
            if actual_crc != expected_crc:
                raise ValueError("screenshot CRC mismatch")
            path = self.output / f"screenshot-{request_id:06d}.png"
            temporary = path.with_suffix(".png.part")
            temporary.write_bytes(data)
            os.replace(temporary, path)
            self.pending_screenshot_ids.remove(request_id)
            print(f"screenshot: {path}", flush=True)
            return "SCREENSHOT"
        if line.startswith("ERROR SCREENSHOT"):
            self.pending_screenshot_ids.clear()
        print(f"vita: {line}", flush=True)
        return line

    @staticmethod
    def append_bounded(path: Path, data: bytes, maximum: int) -> None:
        if len(data) > maximum:
            raise ValueError(f"payload exceeds bounded log size for {path.name}")
        try:
            current_size = path.stat().st_size
        except FileNotFoundError:
            current_size = 0
        if current_size + len(data) > maximum:
            old_path = path.with_suffix(path.suffix + ".old")
            old_path.unlink(missing_ok=True)
            os.replace(path, old_path)
        with path.open("ab") as stream:
            stream.write(data)

    def wait_for(self, prefix: str, timeout: float = 30.0) -> str:
        deadline = time.monotonic() + timeout
        previous_timeout = self.sock.gettimeout()
        try:
            while time.monotonic() < deadline:
                self.sock.settimeout(max(0.1, deadline - time.monotonic()))
                # Keep all asynchronous binary frames on the one bounded parser.
                # In particular, UPDATERLOG is sent immediately after the
                # handshake and may race an interactive command response.
                line = self.receive_one()
                if line.startswith(prefix):
                    return line
                if line.startswith("ERROR "):
                    raise RuntimeError(line)
        finally:
            self.sock.settimeout(previous_timeout)
        raise TimeoutError(f"timed out waiting for {prefix}")

    def stage(self, vpk: Path, apply: bool) -> None:
        tar_path = self.output / "update.tar"
        size, crc = prepare_update(vpk, tar_path)
        print(f"prepared {tar_path} ({size} bytes, CRC32 {crc:08x})", flush=True)
        previous_timeout = self.sock.gettimeout()
        try:
            # A real Vita can write the bounded update stream much more slowly
            # than it sends telemetry. Keep the ordinary interactive timeout
            # strict, but do not tear down a healthy transfer after 15 seconds.
            self.sock.settimeout(UPDATE_IO_TIMEOUT)
            self.send_line(f"UPDATE {size} {crc:08x}")
            with tar_path.open("rb") as stream:
                while chunk := stream.read(64 * 1024):
                    self.sock.sendall(chunk)
            self.wait_for(f"STAGED {crc:08x}", timeout=UPDATE_IO_TIMEOUT)
            if apply:
                print(DEPLOY_CONFIRMATION_WARNING, flush=True)
                self.send_line(f"APPLY {crc:08x}")
                self.wait_for("ACCEPTED APPLY", timeout=30.0)
                print(APPLY_ACCEPTED_NOTICE, flush=True)
        finally:
            self.sock.settimeout(previous_timeout)


def read_token(path: Path) -> str:
    size = path.stat().st_size
    if size <= 0 or size > MAX_TOKEN_BYTES + 2:
        raise ValueError(f"token file must be no larger than {MAX_TOKEN_BYTES} bytes")
    token = path.read_text(encoding="ascii").strip()
    if not (32 <= len(token) <= MAX_TOKEN_BYTES) or any(
        c not in "0123456789abcdefABCDEF" for c in token
    ):
        raise ValueError(
            f"token file must contain 32 to {MAX_TOKEN_BYTES} hexadecimal characters"
        )
    return token


def serve_session(
    connection: socket.socket,
    peer: tuple[str, int],
    token: str,
    output: Path,
) -> bool:
    with connection:
        connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        connection.settimeout(SOCKET_IO_TIMEOUT)
        reader = SocketReader(connection)
        hello = reader.line()
        expected = f"HELLO {PROTOCOL} {TITLE_ID}"
        # Older diagnostics builds ended the greeting after TITLE_ID. New builds
        # append their compile stamp so a reconnect can prove which eboot is live.
        if hello != expected and not hello.startswith(expected + " "):
            raise RuntimeError(f"unexpected client hello from {peer[0]}: {hello!r}")
        build_id = hello[len(expected) :].strip() or "legacy-unknown"
        if len(build_id) > MAX_BUILD_ID_BYTES or any(
            ord(char) < 0x20 or ord(char) > 0x7E for char in build_id
        ):
            raise RuntimeError(f"invalid Vita build identifier from {peer[0]}")
        connection.sendall(f"WELCOME {PROTOCOL} {token}\n".encode("ascii"))
        (output / "connected-build.txt").write_text(build_id + "\n", encoding="ascii")
        print(
            f"Authenticated Vita connection from {peer[0]} (build {build_id})",
            flush=True,
        )
        print(
            "Commands: shot | loadmap MAP | freshmap MAP | "
            "setview X Y Z YAW PITCH [ROLL FOV] | physics 30|60 | "
            "vsync on|off | framecap on|off | "
            "translucent on|off | gui on|off | directlight on|off | "
            "lightmath on|off | "
            "lod on|off | "
            "compositegamma on|off | compositeprobe on|off | "
            "stage VPK | deploy VPK | "
            "restart | status | quit",
            flush=True,
        )
        print(
            "Note: deploy is confirmation-gated on real Vita; SceShell asks "
            "before closing Amnesia.",
            flush=True,
        )
        session = Session(connection, reader, output)

        while True:
            readable, _, _ = select.select([connection, sys.stdin], [], [], 1.0)
            if sys.stdin in readable:
                command = sys.stdin.readline()
                if not command:
                    return True
                command = command.strip()
                if not command:
                    continue
                verb, _, argument = command.partition(" ")
                if verb == "shot" and not argument:
                    if session.screenshot_counter >= 0xFFFFFFFF:
                        raise ValueError("screenshot request ID space is exhausted")
                    session.screenshot_counter += 1
                    session.pending_screenshot_ids.add(session.screenshot_counter)
                    session.send_line(f"SCREENSHOT {session.screenshot_counter}")
                elif verb in ("loadmap", "freshmap") and argument:
                    try:
                        map_path = safe_relative_map_path(argument)
                    except (UnicodeError, ValueError) as error:
                        print(f"Invalid map path: {error}", flush=True)
                    else:
                        wire_verb = "LOADMAP_FRESH" if verb == "freshmap" else "LOADMAP"
                        session.send_line(f"{wire_verb} {map_path}")
                elif verb == "setview" and argument:
                    try:
                        view_arguments = safe_setview_arguments(argument)
                    except ValueError as error:
                        print(f"Invalid view: {error}", flush=True)
                    else:
                        session.send_line(f"SETVIEW {view_arguments}")
                elif verb == "physics" and argument:
                    try:
                        wire_command = physics_wire_command(argument)
                    except ValueError as error:
                        print(f"Invalid physics cadence: {error}", flush=True)
                    else:
                        session.send_line(wire_command)
                elif verb == "vsync" and argument:
                    try:
                        wire_command = vsync_wire_command(argument)
                    except ValueError as error:
                        print(f"Invalid VSync callback wait: {error}", flush=True)
                    else:
                        session.send_line(wire_command)
                elif verb == "framecap" and argument:
                    try:
                        wire_command = framecap_wire_command(argument)
                    except ValueError as error:
                        print(f"Invalid frame cap: {error}", flush=True)
                    else:
                        session.send_line(wire_command)
                elif verb in (
                    "translucent", "gui", "directlight", "lightmath", "lod",
                    "compositegamma", "compositeprobe",
                ) and argument:
                    try:
                        wire_command = render_ab_wire_command(verb, argument)
                    except ValueError as error:
                        print(f"Invalid renderer A/B command: {error}", flush=True)
                    else:
                        session.send_line(wire_command)
                elif verb in ("stage", "deploy") and argument:
                    session.stage(Path(argument).expanduser().resolve(), verb == "deploy")
                elif verb == "restart" and not argument:
                    session.send_line("RESTART")
                elif verb == "status" and not argument:
                    print(json.dumps(session.last_telemetry, indent=2, sort_keys=True), flush=True)
                elif verb == "quit" and not argument:
                    return True
                else:
                    print(
                        "Unknown command. Use: shot | loadmap MAP | freshmap MAP | "
                        "setview X Y Z YAW PITCH [ROLL FOV] | physics 30|60 | "
                        "vsync on|off | framecap on|off | "
                        "translucent on|off | gui on|off | directlight on|off | "
                        "lightmath on|off | "
                        "lod on|off | "
                        "compositegamma on|off | compositeprobe on|off | "
                        "stage VPK | "
                        "deploy VPK | restart | status | quit",
                        flush=True,
                    )
            if connection in readable:
                session.receive_one()
    return False


def serve(args: argparse.Namespace) -> int:
    token = read_token(args.token_file)
    try:
        bind_address = ipaddress.ip_address(args.host)
    except ValueError as error:
        raise ValueError("--host must be a numeric IPv4 address") from error
    if not isinstance(bind_address, ipaddress.IPv4Address):
        raise ValueError("--host must be an IPv4 address")
    if bind_address.is_unspecified or bind_address.is_multicast or str(bind_address) == "255.255.255.255":
        raise ValueError("refusing a wildcard, multicast, or broadcast bind address")
    if not (1 <= args.port <= 65535):
        raise ValueError("--port must be between 1 and 65535")

    host = str(bind_address)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        listener.bind((host, args.port))
        listener.listen(1)
        print(f"Vita DevLink listening only on {host}:{args.port}", flush=True)
        while True:
            print("Waiting for the diagnostics build…", flush=True)
            while True:
                readable, _, _ = select.select([listener, sys.stdin], [], [], 1.0)
                if sys.stdin in readable:
                    command = sys.stdin.readline()
                    if not command or command.strip() == "quit":
                        return 0
                    if command.strip():
                        print("That command requires a connected Vita; use quit to stop.", flush=True)
                if listener in readable:
                    connection, peer = listener.accept()
                    break
            try:
                if serve_session(connection, peer, token, output):
                    return 0
            except (EOFError, OSError, RuntimeError, TimeoutError, ValueError) as error:
                connection.close()
                print(
                    f"Vita connection from {peer[0]} ended: {error}; listening again",
                    file=sys.stderr,
                    flush=True,
                )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    serve_parser = subparsers.add_parser("serve", help="listen for the Vita diagnostics build")
    serve_parser.add_argument("--host", default=DEFAULT_HOST)
    serve_parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    serve_parser.add_argument("--token-file", type=Path, required=True)
    serve_parser.add_argument("--output", type=Path, default=Path("build/vita-devlink"))
    serve_parser.set_defaults(function=serve)

    prepare_parser = subparsers.add_parser("prepare", help="prepare a bounded updater tar from a VPK")
    prepare_parser.add_argument("vpk", type=Path)
    prepare_parser.add_argument("output", type=Path)

    args = parser.parse_args()
    if args.command == "prepare":
        size, crc = prepare_update(args.vpk.resolve(), args.output.resolve())
        print(f"{args.output}: {size} bytes, CRC32 {crc:08x}")
        return 0
    try:
        return args.function(args)
    except (EOFError, OSError, RuntimeError, TimeoutError, ValueError, zipfile.BadZipFile) as error:
        print(f"vita-devlink: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
