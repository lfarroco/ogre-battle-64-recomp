---
paper: 1
order: 1
status: published
date: 2026-12-20
title: Static Recompilation and N64 Internals
subtitle: Lifting 5,038 MIPS functions, 45 overlapping streamed overlays, two custom RSP microcodes, and a 1,693-step scene VM from a 40 MB Nintendo 64 ROM.
summary: How Ogre Battle 64 reached 100% static recompilation: overlapping streamed banks, cross-bank dispatch, recompiler mis-binding traps, the 25-scene dispatcher and 1,693-step script VM, custom LZ/njpeg assets, and the 32 KiB SRAM save system.
---

# Static Recompilation and N64 Internals

## Abstract

*Ogre Battle 64: Person of Lordly Caliber* (USA, Rev A) is a 40 MB Nintendo 64 strategy RPG with a heavily banked executable layout, custom compression, a hybrid CPU/RSP JPEG backdrop pipeline, and a scripted scene virtual machine. Using `splat`, `N64Recomp`, `RSPRecomp`, and `N64ModernRuntime`, this port reached 100.00% static recompilation of the ROM's MIPS code span (`0x001000..0x2B8B70`, excluding the `0x0DDF80..0x0E4910` display-list and texture blob): 5,038 registered functions across 10 base sections and 45 streamed overlay records (35 bank units), plus recompiled audio (`M_AUDTASK`) and Nintendo-JPEG (`M_NJPEGTASK`) RSP microcodes. The native port has been played from start to finish.

This paper records the binary architecture of the game, the four recompiler failure modes that caused the hardest bugs during bring-up, and the N64 hardware and game-engine mechanisms uncovered along the way.

---

## 1. Scope and Recompilation Pipeline

Static recompilation translates a ROM's MIPS III machine code ahead of time into portable C functions. Each function receives a `uint8_t* rdram` pointer and a `recomp_context* ctx` holding the guest register file, and compiles natively with Clang, GCC, MSVC, or Emscripten.

| Component | Count / Span | Notes |
|---|---|---|
| ROM code span | `0x001000..0x2B8B70` | Excludes `0x0DDF80..0x0E4910` (display lists and textures) |
| Base sections | 10 | Resident boot/kernel, libultra, and boot overlays (`streamedA`, `streamedB`) |
| Streamed overlay records | 45 | Grouped into 35 compiled bank units (`BankA`..`BankAI`) |
| Registered MIPS functions | 5,038 | 100.00% coverage (`tools/recompcov.py`), zero uncompiled gaps |
| Recompiled RSP microcodes | 2 | Audio (`0x8009E050`) and `njpeg` (`0x8009ED80`) |
| Graphics microcodes (HLE) | 3 | `F3DEX2 2.08`, `F3DEX2.NoN 2.08`, and `S2DEX2 2.08` |

The pipeline has three stages:

1. **Disassembly and linking (`splat` + `mips-linux-gnu-ld`)**: splits the ROM into assembly segments and links `build/ogrebattle64.elf` plus one ELF per bank unit (`build/bank*.elf`).
2. **Static lifting (`N64Recomp` + `RSPRecomp`)**: translates each ELF into C under `RecompiledFuncs/`, `Bank*Funcs/`, and `RspFuncs/`.
3. **Runtime registration (`N64ModernRuntime` + `app/src/bank_overlays.cpp`)**: links the lifted C against native OS/hardware bridges (`osPiStartDma`, `osViSwapBuffer`, `osAiSetNextBuffer`, `osSpTaskStartGo`) and binds streamed overlay function tables dynamically whenever the game DMAs a bank into RDRAM.

A single rule governs debugging in this pipeline: generated C is an intermediate build artifact, never ground truth. Every control-flow or data-layout claim is verified against `mips-linux-gnu-objdump -d` on the linked ELFs and the raw ROM bytes.

---

## 2. Streamed Overlays and Overlapping RAM Windows

The Nintendo 64 has 4 MiB of RDRAM (8 MiB with the Expansion Pak, which Ogre Battle 64 uses for its memory map). Rather than keeping all gameplay code resident, Ogre Battle 64 streams 45 overlay modules from ROM into shared RAM windows at runtime.

### Shared RAM arenas

Multiple unrelated subsystems occupy the same virtual address range at different times in the game. A small sample of the shared windows documented in [`docs/reference/banks.md`](../reference/banks.md):

| RAM Window | Resident Modules | Bank Units |
|---|---|---|
| `0x80197B90` | Records 0, 1, 2, 15, 17 and overlay C | A, B, D, E |
| `0x8019A7C0` | Name/birthday form (`0x07`), world map (`0x05`), Organize Screen (`0x06`) | H, M, S |
| `0x801D0860` | Record 10a, closing movie (`0x16`), `0xE80` battle setup fragment | J, I, AH |
| `0x801E6FD0` | Combat engine, record 10b | X, C |
| `0x80214FA0` | 13 mission, combat, shop, and settings modules | P, Q, R, V, W, Y, Z, AA..AF |
| `0x8022ACB0` | Chapter animation ("Prologue" card) and alternate cutscene bank | K, L |
| `0x802395E0` | Cutscene dialogue engine (step >= 2) and alternate bank | G, F |

### Recovering exact boundaries from the game's own cache brackets

Early overlay splits relied on guessing code/data boundaries from disassembly. In session 73, inspecting the game's generated DMA loader blocks eliminated guesswork completely. Every standard bank load emits the same sequence:

```asm
lui   a0, %hi(rom_start)
addiu a0, a0, %lo(rom_start)
lui   a1, %hi(ram_base)
addiu a1, a1, %lo(ram_base)
lui   a2, %hi(rom_end)
addiu a2, a2, %lo(rom_end)
jal   func_8009DA50             ; bank_dma(rom_start, ram_base, size)
subu  a2, a2, a0                ; size = rom_end - rom_start
```

Each DMA call is bracketed by three maintenance calls:

- `func_800900C0(ram_base, code_size)` — instruction cache invalidate (`osInvalICache`)
- `func_80090010(code_end, data_size)` — data cache writeback/invalidate
- `func_80093380(data_end, bss_size)` — BSS zero-fill

Those three calls encode the exact linker boundaries the original developers built: total module size from `subu`, the code/data split from the icache/dcache bracket, and BSS size from the zero-fill call. [`tools/arenamap.py`](../../tools/arenamap.py) scans every ELF for this pattern offline in ~10 seconds, verifying all loader-pattern banks and proving that the single uncovered ROM gap (`0x0DDF80..0x0E4910`) contains no `jal 0x8009DA50` loader.

### Table-driven loads and late-discovered modules

Not every module uses a literal `lui`/`addiu` loader block. `func_ovlB_80221D50` indexes a `0x28`-byte descriptor table at `0x80229DDC` by `D_80193700` to read `ram`, `rom_start`, `rom_end`, `bss`, and `entry` dynamically. Two late discoveries came from this class of dynamic loading:

1. **Record 16 (scene `0x14`, Witch's Den)**: not present as a standalone segment-table entry. Entry 13 declares `ROM 0x275820..0x279FF0 -> RAM 0x802210E0` (unit C), and the game then streams a second `0x7840`-byte module from `ROM 0x279FF0` to `RAM 0x802258B0`. Because three other arenas overlap that range, 125 distinct call targets across eight units reach into it. Compiling it as bank unit AG resolved scene `0x14` with zero stubs.
2. **The `0xE80` neutral-encounter fragment (unit AH)**: both scene `0x0D`'s enter (`func_80178568`) and scene `0x0E`'s enter (`func_80177754`) stream `ROM 0x0023A370` (`0xE70` code, `0x10` data) to `RAM 0x801D0860`. Normal mission battles worked without it because participating squads already existed on the field. Neutral encounters create their wild monster unit inside this fragment (`func_801D1508` scans the 30 unit slots at `0x801F0CD0`), so without unit AH every neutral encounter started with an empty enemy side and awarded an instant victory.

An unmapped record is never evicted by the runtime, so the previously loaded bank's functions remain bound at those addresses. A frozen screen with no missing-stub log is often caused by an `UNKNOWN module` DMA leaving stale code mapped.

---

## 3. Four Recompiler Mis-Binding Failure Modes

When recompiled code crashes or corrupts state, the fault is frequently a static binding mismatch rather than a game bug. Four distinct classes appeared repeatedly during bring-up.

### 3.1 Cross-bank fixed-address calls

If unit A contains both a caller and a callee at a swappable RAM address `0x8023xxxx`, `N64Recomp` resolves `jal 0x8023xxxx` as a direct C function call to unit A's local symbol. When the game later DMAs a different bank into `0x8023xxxx`, the caller still invokes unit A's compiled C body with the wrong register and stack-frame contract.

The rule enforced by [`tools/cross_bank.py`](../../tools/cross_bank.py) is structural: **never compile a swappable RAM range into the same unit as code that calls into it from another record.** When the target address is external to the caller's unit, `N64Recomp` emits `LOOKUP_FUNC(addr)` instead of a direct C call, and the runtime's DMA-updated function map dispatches to whichever bank is currently resident. `make bank-recomp` runs `cross_bank.py check-banks` automatically to catch violations at build time.

### 3.2 Prologue-less merged tails

In MIPS assembly, one function can fall through into or jump to the middle of another routine, sharing its stack frame. In `bankRec14b`, `0x802399AC` has no prologue: it is the continuation of `func_ovlC_80239874` and expects `sp+0x1EC`, `s0`, and floating-point registers to be initialized by its predecessor. Calling `0x802399AC` directly via `jal` executes a body whose frame contract the caller never established.

In session 45, inspecting `bankRec14c` (the module scene `0x0D` streams into the same RAM for steps >= 2) showed that `0x802399AC` and `0x80239C24` are ordinary function entries in `bankRec14c`. A prologue-less `jal` target in one bank is a signal that the call targets a different resident bank, not proof of a shared tail. `make midfunc` audits all 23 prologue-less tails across the build, listing the registers and stack slots each reads before writing.

### 3.3 Function size overrides

`N64Recomp` supports manual `function_sizes` overrides in `config/config.toml` and `config/banks/config-bank*.yaml` for functions whose bounds heuristic stops early. If an override extends even four bytes past the next function's entry point, the recompiler merges the two functions and redirects every `jal` targeting the second function into the first.

Two major walls came from this exact error:

- Session 41: `func_801AFC2C` had an override of `0x4A8` instead of `0x4A4`, swallowing the following function entry.
- Session 86: four oversized `function_sizes` overrides leaked the frame-pump thread's stack, crashing the credits screen (scene `0x11`).

### 3.4 MIPS `%lo` sign-extension and invisible register-relative accesses

MIPS loads 32-bit addresses using a `lui` (load upper immediate) followed by a signed 16-bit offset in `addiu`, `lw`, or `sw`. When bit 15 of the low halfword is set, the offset is negative, so the assembler adds 1 to the `lui` immediate:

```asm
lui at, 0x800b           ; %hi(0x800a83b8) = 0x800b
lw  v0, -31816(at)       ; 0x800b0000 - 0x7c48 = 0x800a83b8
```

Reading `lui 0x800b` and the unsigned hex `0x83b8` together yields `0x800B83B8`, which is off by `0x10000`. Earlier notes recorded the save globals and asset cache word under `0x800B8xxx` until session 217 reconciled them against `mips-linux-gnu-nm build/ogrebattle64.elf` (`0x800A83B8`, `0x800A83BC`, `0x800A8240`, `0x800ABD70`).

A related trap affects code search: register-relative stores such as `lui $s5, %hi(base); addiu $s5, %lo(base); sh $a0, 0($s5)` never reference the target symbol name in generated C or disassembly. Grepping for `D_8018F1C0` misses the VM's writes to it; finding all writers requires abstract interpretation over constant GPR bases (used in `docs/notes-item-re.md` and `tools/scenemap.py`).

---

## 4. Scene Architecture: 25 Scenes and a 1,693-Step VM

### The accessor table and descriptor lifecycle

`func_80075BC0` is the game's top-level scene dispatcher. At boot it populates a 25-entry table `D_800AF028[0..24]` with tiny 1–3 instruction accessor stubs, one per scene type (`0x00` through `0x18`). Each accessor returns a pointer to a five-word descriptor stored in `streamedB`:

| Offset | Field | Caller | Lifecycle |
|---|---|---|---|
| `+0x00` | `enter` | `0x80075F58` (`jalr`) | Runs once on scene entry |
| `+0x04` | `update` | `0x8007265C` (`jalr`) | Runs every frame inside `func_80072398` |
| `+0x08` | `hook` | `0x80072544` (`jalr`) | Second per-frame callback |
| `+0x0C` | `leave` | `0x8007602C` (`jalr`) | Runs once on scene exit |
| `+0x10` | `bank_mask` | `func_800761E4`, `func_80076324` | Bitmask of streamed bank records required by the scene |

Some scenes choose between two descriptors dynamically based on game state: scenes `0x03` (mission) and `0x06` (Organize) branch on `D_80193700`, and scene `0x17` (tutorial) branches on bit 3 of `0x80196B0C`.

Before entering a scene, the dispatcher writes `0xFFFF` into the pending-scene word `D_800C4C26` (`0x80075F54`) and spins while it remains `0xFFFF` (`0x80075FB8`). Any subsystem requests a transition by storing `0x8000 | scene_id` into `D_800C4C26`. Across the entire ROM, there are only 39 store sites in 30 functions that write `D_800C4C26`, enumerated offline in 3 seconds by [`tools/scenemap.py`](../../tools/scenemap.py).

At boot, a single branch at `0x800721DC` tests bit `0x1000` (Start) in the controller-0 poll buffer `D_800E79B0`: holding Start enters scene `0x18` (the Controller Pak management menu); otherwise the boot enters scene `0x09` (the boot intro).

### Scene versus step: the New Game VM

Ogre Battle 64 does not allocate a separate scene type for each cutscene or dialogue. All 200+ dialogues, cutscenes, chapter cards, and opening forms execute through two reusable scenes driven by a script virtual machine:

```
title (0x04) -> 0x02 -> 0x0D -> 0x02 -> 0x0D -> ...
```

- **Scene `0x02`** (descriptor `0x8018FC50`) is a one-frame loader whose enter (`func_80178920`) schedules scene `0x0D`.
- **Scene `0x0D`** (descriptor `0x8018FC3C`, mask `0x40007C14`) runs one scripted step per visit and then schedules the next scene. Its enter (`func_80178568`) chooses between movie mode (`D_8018F1C0 == 0` or bit 15 set, loading records 10a/10b) and the cutscene/dialogue engine (non-zero, loading records 14a/14b).
- **The script VM** (`func_80170974`) executes 16 opcodes per visit. Opcode `0x10` writes the step index into `D_8018F1C0` and the next scene into `D_8018F1C2` (copied into `D_800C4C26` after the visit). Opcode `0xFF` writes directly to the hidden Chaos Frame byte at `0x801936C9`.

The scripted step table itself is asset `0x19A8804` (ROM `0x1F3CA54`): a `u32` payload size followed by 1,693 `u32` asset IDs (1,499 distinct), indexed by `D_8018F1C0 & 0xFFF`. Each entry points to an LZ-compressed step descriptor. `func_ovlC_80227E64` reads the descriptor's trailing `0xFF00000N` command word, maps `1..8` through `0x8022ABE0` to setup commands `-3..-10`, and `func_ovlC_8022683C` dispatches through `0x8022ABA0` to stream the step's bank module:

- Steps **1..19**: opening movie, cathedral dialogue, name/birthday form, and tarot questions.
- Steps **970..974**: the five phases of the closing movie.
- Steps **1073..1077**: the five phases of the "Prologue" chapter card animation (command `-8`, streaming bank unit K at `ROM 0x286BA0` to `RAM 0x8022ACB0`).

In sessions 40–41, reading the `0x02 <-> 0x0D` alternation from assembly alone led to misclassifying it as an attract loop and mistaking `func_80178568` for a per-frame update. Asking the developer what the New Game sequence actually displays resolved both errors immediately and established Rule 1 of [`AGENTS.md`](../../AGENTS.md): assembly gives mechanism, while a player who knows the game gives intent.

---

## 5. Assets, Custom Compression, and `njpeg` Backdrops

### Asset addressing and the LZ token stream

Every asset ID is a 28-bit offset from ROM `0x594250`:

```c
uint32_t rom_offset = (asset_id & 0x0FFFFFFF) + 0x594250;
uint32_t payload_size = read_u32_be(rom + rom_offset);
// payload bytes start at rom_offset + 4
```

Three functions form the complete asset pipeline: `func_8009DAF4` returns the payload size, `func_8009DBB8` DMAs `payload_size` bytes from `rom_offset + 4`, and `func_8009DD38` allocates the decompressed buffer (`func_8007A7E0` reads the big-endian `u32` decompressed size at the payload start) and runs the LZ decompressor `func_8007A110`.

The LZ format uses a single flag byte `b` per token, tested in priority order ([`tools/ogrelz.py`](../../tools/ogrelz.py)):

| Condition | Token Type | Length | Offset / Payload |
|---|---|---|---|
| `b & 0x80` | Short back-reference | `((b >> 3) & 0xF) + 3` | `((b & 7) << 8) \| next` |
| `b & 0x40` | Literal run | `(b & 0x3F) + 1` | Next `length` bytes |
| `b & 0x20` | Short zero run | `(b & 0x1F) + 2` | `0x00` repeated |
| `b & 0x10` | Long back-reference | `4 + (b & 0xF) + ((hi >> 2) & 0x30)` | `((hi & 0x3F) << 8) \| lo` |
| `b == 0` | Far back-reference | `next + 5` | `(hi << 8) \| lo` |
| `b == 1` | `0xFF` run | `next + 3` | `0xFF` repeated |
| `b == 2` | Long zero run | `next + 3` | `0x00` repeated |

Back-references copy from `dst - offset - 1` one byte at a time so overlapping runs work as RLE. Dialogue text, step descriptors, and map graphics all use this format. A reliable offline faithfulness check is requiring `consumed == payload_size` at stream end: any misread token desynchronizes the stream before the boundary. Running `tools/ogrelz.py` over the world map's 13 assets passed 13/13 exactly, and live RDRAM for asset `0x01DD210A` matched the offline decode across all 21,128 bytes.

### Hybrid CPU/RSP `njpeg` backdrops

Full-screen cutscene and dialogue backdrops (75 assets total, 42 of them 320×240) are stored in a custom `'HU'`/`'HUFF'` container rather than LZ. For example, the New Game cathedral (asset `0x00183352`, ROM `0x7175A2`, payload `0x5AE0` bytes) begins with:

```
48 55 fe 00 01 40 00 f0 48 55 46 46 01 2c
'H''U' scale width=320 height=240 'H''U''F''F' mbs=300
```

Decoding and displaying a backdrop crosses three processors:

1. **MIPS CPU**: `func_8008B250` performs Huffman decoding into an `mbs * 768` byte buffer.
2. **RSP (`M_NJPEGTASK`, task type 4, ucode `0x8009ED80`)**: runs inverse DCT and dequantization in place to produce 16-bit YUV macroblocks (`[U, Y_even, V, Y_odd]`), with `data_size = mbs` and `yield_data_size = scale`. The cathedral step submits four tasks of 300, 165, 180, and 99 macroblocks. `RSPRecomp` compiles this microcode into `RspFuncs/njpeg_ucode.cpp`.
3. **RDP via S2DEX2 (`0x800A5110`)**: draws the 300 16×16 YUV16 macroblocks using `G_OBJ_MOVEMEM` (`0xDC`) and `G_OBJ_RECTANGLE_R` (`0xDA`), converting YUV to RGB with the `G_SETCONVERT` matrix (`k0=175, k1=469, k2=423, k3=222`, sign-extended and scaled as `2*K + 1` to `351, -85, -177, 445`).

---

## 6. Memory Layout and the 32 KiB SRAM Save System

### RDRAM byte order and VI scanout offset

`N64ModernRuntime` stores 32-bit RDRAM words in host little-endian order so 32-bit word loads require no byte swap. Consequently, logical guest bytes live at `addr ^ 3` and logical 16-bit halfwords live at `addr ^ 2`. Every host-side reader, debugger, and audio/framebuffer bridge must respect this XOR transform.

The game maintains three 320×240 RGBA5551 framebuffers listed in `0x800A8204` (`0x000400`, `0x025C00`, `0x04B400`, pitch 640 bytes) plus three 640-wide targets in the heap (`0x1BA780`, `0x250800`, `0x2E6840`). A subtle N64 quirk sits between the RDP and the Video Interface: the RDP renders to `framebuffer`, while the standard NTSC `OSViMode` sets `origin = 0x280`, causing the VI to scan out starting one 640-byte row into the buffer (`framebuffer + 0x280`). Matching scanout buffers by exact address equality fails; renderers must match by containment.

### 32 KiB SRAM geometry, offset-seeded checksums, and suspend saves

Ogre Battle 64 saves to 32 KiB battery-backed SRAM at physical `0x08000000` (`OSPiHandle` base `0xA8000000`, built in `func_8008A040`), with the Controller Pak used only for copies and backups.

| Device Offset | Size | Magic (`+0x04`) | Purpose |
|---|---|---|---|
| `0x0000` | 16 bytes | `QuestOG3` | Device header |
| `0x0010` | 6,224 bytes (`0x1850`) | `QuestOG3` | Save Slot 0 |
| `0x1860` | 6,224 bytes (`0x1850`) | `QuestOG3` | Save Slot 1 |
| `0x30B0` | 19,176 bytes (`0x4AE8`) | `QuestOG3` | Suspend-save record (slot index 15) |

Only two normal save slots exist because `0x10 + 2 * 0x1850 == 0x30B0`, where record 15 begins. Each record starts with two `u16` checksums (`+0x00` byte sum via `0x80075A84`, `+0x02` set-bit count via `0x80075B00`) computed over `+0x0C` to the end of the record.

Two implementation quirks stood out during reverse engineering:

- **Offset-seeded checksums**: on SRAM, both checksums are seeded with the record's device offset (`0x10`, `0x1860`, or `0x30B0`). A valid 6,224-byte save record copied to a different slot fails validation. On a Controller Pak, the same two functions run with seed `0`, so importing a Controller Pak note into SRAM requires reseeding both halfwords (`tools/sramsave.py`).
- **Reversed `memcpy` arguments**: the save cluster's internal `memcpy` (`0x80093060`) copies from its first argument (`src`) to its second (`dst`), the reverse of C and libultra `bcopy`/`memcpy` conventions.

Loading the suspend save (record 15) calls `func_80074834(15)` at `0x801A9BCC`, which blanks the 12-byte header at `0x30B0` (leaving the 19,164-byte payload untouched) and commits the 32 KiB image through `save_commit(0x37081383)`. Because `save_record15_validate` treats a zero first word as empty, zeroing those 12 bytes deletes the suspend point. Once this path was verified, the bundled `Permanent Suspend Save` mod needed only a single `RECOMP_PATCH` on `func_80074834` that skips the header wipe for slot 15 while keeping all other slots intact.

---

## 7. Engineering Takeaways

1. **Use the binary's own invariants instead of heuristics.** The game's icache/dcache/BSS brackets gave exact code/data/BSS boundaries for all streamed banks without manual tuning, and the LZ `consumed == payload_size` invariant verified the asset decoder without running the game.
2. **Enforce architectural boundaries in the build.** Overlapping overlays are safe only when cross-bank calls go through runtime lookup. Turning that invariant into a failing build step (`cross_bank.py check-banks`, `make midfunc`) prevented silent re-introduction of mis-bound calls across 35 bank units.
3. **Never treat generated code as primary evidence.** Disassembly of the linked ELF and raw ROM bytes caught oversized function overrides, dead delay-slot emissions, and `0x10000` `%lo` sign-extension mistakes that generated C obscured.
4. **Separate mechanism from intent.** Assembly shows what a dispatcher or VM executes; it rarely says what a player expects to see. Consulting the developer as the intent oracle turned multi-session stalls into 5-minute clarifications.

---

## References

- [`docs/reference/banks.md`](../reference/banks.md) — Complete streamed bank table, loader pattern, and arena map
- [`docs/reference/scene-dispatch.md`](../reference/scene-dispatch.md) — 25 scene types, descriptor lifecycle, and pending-scene writes
- [`docs/reference/scene-script.md`](../reference/scene-script.md) — Scene-script VM opcodes and the 1,693-entry step table
- [`docs/reference/assets.md`](../reference/assets.md) — Asset ID mapping, LZ token table, and `njpeg` containers
- [`docs/reference/gbi.md`](../reference/gbi.md) — Microcode XXH3-64 hashes, S2DEX2 commands, and YUV16 conversion
- [`docs/reference/save.md`](../reference/save.md) — 32 KiB SRAM geometry, checksums, and suspend-save mechanism
- [`docs/reference/memory.md`](../reference/memory.md) — RDRAM layout, framebuffers, and `%lo` sign-extension notes
