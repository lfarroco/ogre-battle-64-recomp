---
title: Technical Whitepapers
subtitle: Engineering notes, N64 architecture discoveries, and software lessons from the 100% static recompilation of Ogre Battle 64: Person of Lordly Caliber.
---

# Technical Whitepapers

This series documents the architecture, bugs, and engineering methods behind the native and WebAssembly static recompilation of *Ogre Battle 64: Person of Lordly Caliber* (USA, Rev A). Every address, instruction sequence, and measurement in these papers is verified against the repository's disassembly, [decision log](../DECISIONS.md), and [reference documentation](../reference/README.md).

## Reading and reproducing

- All papers are maintained as Markdown in [`docs/papers/`](index.md) and rendered into static HTML by [`tools/build_papers.py`](../../tools/build_papers.py).
- Use **Print / PDF** on any paper page to export a print-formatted PDF from the browser.
- This repository contains no copyrighted ROM data or extracted assets. All addresses refer to guest virtual memory (KSEG0) or ROM offsets in a user-supplied USA Rev A `.z64` image.
