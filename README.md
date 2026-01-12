# silly-pistorm-display-cloner

Like the name says: it’s silly, and it clones a display.

This project mirrors the Raspberry Pi framebuffer onto the **Amiga OCS video chipset**, allowing a live Pi display to be shown directly on real Amiga hardware via PiStorm.

---

## Upstream credit

This project is **based on and derived from upstream work by Claude**:

[https://github.com/captain-amygdala/silly-pistorm-display-cloner](https://github.com/captain-amygdala/silly-pistorm-display-cloner)

Claude’s original implementation laid the foundation for framebuffer capture, colour conversion, and planar output to the Amiga. This repository exists to preserve that work and make it usable on **modern Raspberry Pi OS / Debian releases**.

---

## What changed here (kept intentionally minimal)

The changes in this fork focus on **compatibility and buildability**, not feature divergence:

* Works on **Debian Trixie** as well as older **Bookworm**-based systems
* Uses a locally built **Raspberry Pi userland** instead of deprecated distro packages
* Updated build instructions and flags for:

  * Pi Zero / Zero 2 W
  * Pi 4
  * Native builds (`-march=native`)
* No behavioural changes to the display logic itself

In short: **same idea, same behaviour, but made to build and run cleanly on current systems**.

---

## Scope

This remains intentionally *silly*:

* No attempt at perfect sync or scaling
* No abstraction layers
* No modern GPU APIs

Just raw framebuffer capture on the Pi side, and raw OCS bitplanes on the Amiga side.

That simplicity is the point.

