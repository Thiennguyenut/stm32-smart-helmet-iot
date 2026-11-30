"""Kiểm tra giới hạn Flash/RAM của file build, vector khởi động/ngắt, checksum HEX và sự khớp HEX/BIN."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

FLASH_BASE = 0x08000000
FLASH_SIZE = 64 * 1024
RAM_BASE = 0x20000000
RAM_END = RAM_BASE + 20 * 1024
TARGETS = ("smart_helmet",)


def symbols_for(elf):
    result = subprocess.run(["arm-none-eabi-nm", "--defined-only", str(elf)],
                            check=True, capture_output=True, text=True)
    symbols = {}
    for line in result.stdout.splitlines():
        fields = line.split()
        if len(fields) == 3:
            try:
                symbols[fields[2]] = int(fields[0], 16)
            except ValueError:
                pass
    return symbols


def check_hex(path, binary):
    upper = 0
    seen = set()
    eof = False
    for line in path.read_text(encoding="ascii").splitlines():
        if eof:
            raise AssertionError("HEX data after EOF")
        assert line.startswith(":"), "Invalid Intel HEX record"
        record = bytes.fromhex(line[1:])
        assert len(record) == record[0] + 5, "HEX record length"
        assert sum(record) & 0xFF == 0, "HEX checksum"
        offset = int.from_bytes(record[1:3], "big")
        kind = record[3]
        data = record[4:-1]
        if kind == 0:
            address = upper + offset
            assert FLASH_BASE <= address < FLASH_BASE + FLASH_SIZE
            assert address + len(data) <= FLASH_BASE + FLASH_SIZE
            begin = address - FLASH_BASE
            assert binary[begin:begin + len(data)] == data, "HEX/BIN mismatch"
            seen.update(range(begin, begin + len(data)))
        elif kind == 1:
            assert not data
            eof = True
        elif kind == 4:
            assert len(data) == 2
            upper = int.from_bytes(data, "big") << 16
        elif kind == 5:
            assert len(data) == 4
        else:
            raise AssertionError(f"Unexpected HEX type {kind}")
    assert eof and all(index in seen for index in range(236)), "Missing EOF/vectors"


def verify(folder):
    results = []
    for target in TARGETS:
        elf, binary_path, hex_path = (folder / f"{target}.{suffix}" for suffix in ("elf", "bin", "hex"))
        binary = binary_path.read_bytes()
        assert 236 <= len(binary) <= FLASH_SIZE
        symbols = symbols_for(elf)
        vectors = struct.unpack_from("<59I", binary)
        assert vectors[0] == RAM_END, "Initial stack pointer"
        for index, name in ((1, "Reset_Handler"), (15, "SysTick_Handler"), (53, "USART1_IRQHandler"), (54, "USART2_IRQHandler")):
            assert vectors[index] & 1, f"Missing Thumb bit in {name}"
            assert vectors[index] & ~1 == symbols[name] & ~1, f"Wrong {name} vector"
            assert FLASH_BASE <= vectors[index] < FLASH_BASE + len(binary)
        assert symbols["g_pfnVectors"] == FLASH_BASE
        assert RAM_BASE <= symbols["g_app"] < symbols["_ebss"]
        assert symbols["_stack_limit"] == RAM_END - 2048
        assert symbols["_ebss"] + 512 <= symbols["_stack_limit"]
        check_hex(hex_path, binary)
        size = subprocess.run(["arm-none-eabi-size", str(elf)], check=True,
                              capture_output=True, text=True).stdout.splitlines()[1].split()
        static_ram = int(size[1]) + int(size[2])
        results.append({"target": target, "flash_image_bytes": len(binary),
                        "static_ram_bytes": static_ram, "reserved_stack_bytes": 2048,
                        "heap_margin_bytes": 512, "hardware_tested": False,
                        "hex_sha256": hashlib.sha256(hex_path.read_bytes()).hexdigest()})
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    results = verify(args.folder)
    report = json.dumps({"verification": "PASS", "images": results}, indent=2)
    print(report)
    if args.output:
        args.output.write_text(report + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
