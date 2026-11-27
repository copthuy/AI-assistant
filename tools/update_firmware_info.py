"""Refresh the reference firmware-size table in README.md and DOCUMENT.md.

Registered as a PlatformIO post-build script, so the Flash/RAM figures in both
documents always match the most recent build. The section lists mirror the
platform's own size check (espressif32/builder/main.py) to keep the percentages
identical to the `pio run` output.
"""

Import("env")  # noqa: F821 - injected by PlatformIO

import os
import re
import subprocess
from pathlib import Path

FLASH_SECTIONS = (
    ".iram0.text",
    ".iram0.vectors",
    ".dram0.data",
    ".flash.text",
    ".flash.rodata",
)
RAM_SECTIONS = (".dram0.data", ".dram0.bss", ".noinit")
ALL_SECTIONS = FLASH_SECTIONS + RAM_SECTIONS

START = "<!-- FIRMWARE_INFO:START -->"
END = "<!-- FIRMWARE_INFO:END -->"


def _section_sizes(elf):
    sizetool = env.subst("$SIZETOOL")  # noqa: F821
    if not sizetool:
        return {}
    sysenv = os.environ.copy()
    try:
        sysenv["PATH"] = str(env["ENV"]["PATH"])  # noqa: F821
    except KeyError:
        pass
    try:
        out = subprocess.check_output(
            [sizetool, "-A", "-d", str(elf)], text=True, env=sysenv
        )
    except (OSError, subprocess.CalledProcessError) as exc:
        print("[firmware-info] size tool failed: %s" % exc)
        return {}
    sizes = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0] in ALL_SECTIONS:
            sizes[parts[0]] = int(parts[1])
    return sizes


def _app_partition_size(project):
    csv = project / "partitions.csv"
    if csv.exists():
        for line in csv.read_text(encoding="utf-8").splitlines():
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            parts = [p.strip() for p in line.split(",")]
            if len(parts) >= 5 and parts[1] == "app":
                return int(parts[4], 0)
    return 0x300000


def _block(flash, ram, flash_max, ram_max):
    flash_pct = flash / flash_max * 100 if flash_max else 0
    ram_pct = ram / ram_max * 100 if ram_max else 0
    return "\n".join(
        [
            "| Tài nguyên | Sử dụng |",
            "|---|---:|",
            f"| Flash | ~{flash / 1048576:.2f} MB trên phân vùng app "
            f"{flash_max / 1048576:.0f} MB ({flash_pct:.1f} %) |",
            f"| RAM nội bộ | ~{ram / 1024:.0f} KB trên "
            f"{ram_max / 1024:.0f} KB ({ram_pct:.1f} %) |",
            "| PSRAM | Board 2 MB; luồng PCM, WebSocket RX, TX slot, "
            "buffer radio |",
        ]
    )


def _update(path, block):
    try:
        text = path.read_text(encoding="utf-8")
    except OSError:
        return False
    if START not in text or END not in text:
        return False
    new = re.sub(
        re.escape(START) + r".*?" + re.escape(END),
        START + "\n" + block + "\n" + END,
        text,
        count=1,
        flags=re.DOTALL,
    )
    if new == text:
        return False
    path.write_text(new, encoding="utf-8")
    return True


def update_firmware_info(source, target, env):  # noqa: ARG001
    project = Path(env.subst("$PROJECT_DIR"))
    elf = Path(env.subst("$BUILD_DIR")) / (env.subst("$PROGNAME") + ".elf")
    if not elf.exists():
        return

    sizes = _section_sizes(elf)
    flash = sum(sizes.get(s, 0) for s in FLASH_SECTIONS)
    ram = sum(sizes.get(s, 0) for s in RAM_SECTIONS)
    if flash == 0 and ram == 0:
        print("[firmware-info] could not read ELF sizes; docs left unchanged")
        return

    flash_max = _app_partition_size(project)
    ram_max = int(env.BoardConfig().get("upload.maximum_ram_size", 320 * 1024))
    block = _block(flash, ram, flash_max, ram_max)

    changed = []
    for name in ("README.md", "DOCUMENT.md"):
        if _update(project / name, block):
            changed.append(name)
    if changed:
        print(
            "[firmware-info] updated %s (Flash %d B, RAM %d B)"
            % (", ".join(changed), flash, ram)
        )


env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", update_firmware_info)  # noqa: F821
