#!/usr/bin/env python3
# Linux smoke from the fork root: python3 other/tests/debugger/plugin-registry.py --haxe haxe --hl ./hl
import argparse
from pathlib import Path
import select
import socket
import struct
import subprocess
import tempfile


MODULES = 2
MODULE_BYTES = 4
MODULE_ADDED = 0x100


def read_exact(stream, length):
    data = stream.read(length)
    if len(data) != length:
        raise EOFError(f"Debugger sent {len(data)} of {length} bytes")
    return data


def read_int(stream):
    return struct.unpack("<i", read_exact(stream, 4))[0]


def read_handshake(stream):
    assert read_exact(stream, 4) == b"HLD2"
    flags = read_int(stream)
    assert flags & 16, "Expected the debugger module protocol"
    pointer_size = 8 if flags & 1 else 4

    # VM version, PID, thread info, eight primitive alignments, trampoline position.
    read_exact(stream, 8 + pointer_size + 32 + 4)
    modules = read_int(stream)
    for _ in range(modules):
        # Globals pointer, code pointer and size, then the types pointer.
        read_exact(stream, 3 * pointer_size + 4)
        for _ in range(read_int(stream)):
            nops, _, vars_size, large = struct.unpack("<iiiB", read_exact(stream, 13))
            read_exact(stream, (nops + 1) * (4 if large else 2) + vars_size)

    for _ in range(modules):
        # Build ID, bytecode pointer and size, then the table of global offsets.
        read_exact(stream, 16 + pointer_size + 4)
        read_exact(stream, read_int(stream) * 4)
    read_exact(stream, pointer_size)
    return modules


def read_message(stream, expected, phase):
    code = read_int(stream)
    payload = read_exact(stream, read_int(stream))
    assert code == expected, f"{phase}: expected message {expected}, received {code}"
    return payload


def checkpoint(process, expected):
    if not select.select([process.stdout], [], [], 5)[0]:
        raise TimeoutError(f"Host did not reach {expected}")
    actual = process.stdout.readline().rstrip(b"\r\n")
    assert actual == expected, f"Expected {expected!r}, received {actual!r}"


def advance(process):
    process.stdin.write(b"\n")
    process.stdin.flush()


def check_registry(runtime, host, plugin):
    with socket.socket() as reservation:
        reservation.bind(("127.0.0.1", 0))
        port = reservation.getsockname()[1]

    with subprocess.Popen(
        [runtime, "--debug", str(port), host, plugin],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
    ) as process:
        try:
            checkpoint(process, b"ready")
            with socket.create_connection(("127.0.0.1", port), timeout=5) as connection:
                with connection.makefile("rb") as stream:
                    assert read_handshake(stream) == 1, "Handshake must publish the host alone"

                    advance(process)
                    checkpoint(process, b"unloaded")
                    connection.sendall(bytes([MODULES]))
                    summary = read_message(stream, MODULES, "After unloading a plugin")
                    assert struct.unpack_from("<i", summary)[0] == 1

                    advance(process)
                    checkpoint(process, b"permanent plugin loaded")
                    notification = read_message(stream, MODULE_ADDED, "Permanent plugin load")
                    index = struct.unpack_from("<i", notification)[0]
                    assert index == 1, f"Permanent plugin must have index 1, received {index}"

                    connection.sendall(struct.pack("<Bi", MODULE_BYTES, index))
                    bytecode = read_message(stream, MODULE_BYTES, "Permanent plugin bytecode")
                    assert bytecode == plugin.read_bytes()

                    connection.sendall(bytes([MODULES]))
                    summary = read_message(stream, MODULES, "After permanent plugin load")
                    assert struct.unpack_from("<i", summary)[0] == 2

                    advance(process)
                    assert process.wait(timeout=5) == 0
        finally:
            if process.poll() is None:
                process.kill()


def main():
    parser = argparse.ArgumentParser(description="Check the debugger module registry with unloadable plugins")
    parser.add_argument("--haxe", default="haxe")
    parser.add_argument("--hl", default="./hl")
    args = parser.parse_args()
    fixtures = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="hl-debugger-test-") as temp:
        output = Path(temp)
        host, plugin = (output / f"{name}.hl" for name in ("DebugHost", "DebugPlugin"))
        for bytecode in (host, plugin):
            subprocess.run(
                [args.haxe, "-cp", fixtures, "-main", bytecode.stem, "-hl", bytecode],
                check=True,
                timeout=30,
            )
        check_registry(args.hl, host, plugin)
    print("Debugger plugin registry OK")


if __name__ == "__main__":
    main()
