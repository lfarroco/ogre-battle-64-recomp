#!/usr/bin/env python3
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path

SECTION_HEADER_RE = re.compile(r"(?m)^\[\[section\]\]")
ROM_RE = re.compile(r"(?m)^rom\s*=\s*0x([0-9A-Fa-f]+)\s*$")
VRAM_RE = re.compile(r"(?m)^vram\s*=\s*0x([0-9A-Fa-f]+)\s*$")


def split_sections(dump_text: str) -> tuple[str, list[str]]:
    matches = list(SECTION_HEADER_RE.finditer(dump_text))
    if not matches:
        return dump_text, []
    preamble = dump_text[: matches[0].start()]
    sections = [
        dump_text[m.start() : (matches[i + 1].start() if i + 1 < len(matches) else len(dump_text))].strip()
        for i, m in enumerate(matches)
    ]
    return preamble, sections


def section_rom_vram(section_block: str) -> tuple[int | None, int | None]:
    rom_m = ROM_RE.search(section_block)
    vram_m = VRAM_RE.search(section_block)
    rom = int(rom_m.group(1), 16) if rom_m else None
    vram = int(vram_m.group(1), 16) if vram_m else None
    return rom, vram


def run_dump(recomp_bin: Path, config_toml: Path, workdir: Path) -> str:
    res = subprocess.run(
        [str(recomp_bin), str(config_toml), "--dump-context"],
        cwd=str(workdir),
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
    )
    if res.returncode != 0:
        sys.stderr.write(f"merge_mod_syms: N64Recomp failed on {config_toml}:\n{res.stderr}")
        raise SystemExit(res.returncode)
    dump_path = workdir / "dump.toml"
    if not dump_path.exists():
        sys.stderr.write(f"merge_mod_syms: {dump_path} not produced for {config_toml}\n")
        raise SystemExit(1)
    return dump_path.read_text()


def filter_conflicting_data_sections(data_dump_path: Path, bank_rom_vram: dict[int, int]) -> int:
    if not data_dump_path.exists():
        return 0
    preamble, sections = split_sections(data_dump_path.read_text())
    kept: list[str] = []
    dropped = 0
    for block in sections:
        rom, vram = section_rom_vram(block)
        if rom is not None and rom in bank_rom_vram and bank_rom_vram[rom] != vram:
            dropped += 1
            continue
        kept.append(block)
    if dropped:
        out = preamble.rstrip() + ("\n" if preamble.strip() else "")
        out += "\n\n".join(kept) + "\n"
        data_dump_path.write_text(out)
    return dropped


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    recomp_bin = root / "tools" / "N64Recomp" / "build" / "N64Recomp"
    ref_dir = root / "mods" / "reference"
    ref_dir.mkdir(parents=True, exist_ok=True)

    main_toml = root / "config" / "config.toml"
    main_dump = run_dump(recomp_bin, main_toml, ref_dir).rstrip()

    bank_tomls = sorted((root / "config" / "banks").glob("config-bank*.toml"))
    blocks: list[str] = [main_dump]
    bank_rom_vram: dict[int, int] = {}
    bank_section_count = 0

    for bank_toml in bank_tomls:
        with tempfile.TemporaryDirectory() as tmp:
            text = run_dump(recomp_bin, bank_toml, Path(tmp))
            _, sections = split_sections(text)
            for block in sections:
                rom, vram = section_rom_vram(block)
                if rom is not None and vram is not None:
                    bank_rom_vram[rom] = vram
                blocks.append(block)
                bank_section_count += 1

    merged = "\n\n".join(blocks) + "\n"
    (ref_dir / "dump.toml").write_text(merged)
    dropped = filter_conflicting_data_sections(ref_dir / "data_dump.toml", bank_rom_vram)
    print(
        f"merge_mod_syms: wrote mods/reference/dump.toml "
        f"({len(bank_tomls)} bank config(s), {bank_section_count} bank section(s), "
        f"{dropped} conflicting data section(s) dropped)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
