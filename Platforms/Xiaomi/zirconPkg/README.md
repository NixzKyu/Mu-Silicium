# Xiaomi Redmi Note 13 Pro+ 5G (zircon) — Mu-Silicium Port

Device-specific UEFI port for **Xiaomi Redmi Note 13 Pro+ 5G**.

- Codename: `zircon`
- SoC: MediaTek **MT6886** (Dimensity 7200-Ultra)
- Model (global): `23090RA98G`
- Panel: `n16u-42-02-0a-dsc-vdo` (1220 x 2712)

> Status: early bring-up. Build is verified, but real hardware boot has not been fully validated in this workspace.

## What This Port Includes

- Zircon platform package: `Platforms/Xiaomi/zirconPkg`
- MT6886 silicon package: `Silicon/MediaTek/MT6886Pkg`
- Build config: `Resources/Configs/zircon.toml`
- Minimal first-boot memory map and ACPI tables
- UFS + SCSI + FAT stack enabled for internal storage boot path
- USB mass storage drivers included in DSC

## Key Addresses (sourced)

### GIC (from `zircon.dts`, line 387)
`reg = <0x00 0x0c400000 0x00 0x40000 0x00 0x0c440000 0x00 0x200000>`

| Item | Address | Size | Source |
|---|---:|---:|---|
| GIC Distributor | `0x0C400000` | `0x40000` | `zircon.dts:387` |
| GIC Redistributor | `0x0C440000` | `0x200000` | `zircon.dts:387` |

### Arch Timer (from `zircon.dts`, lines 1653-1660)
- Node: `arm,armv8-timer`
- No MMIO register range in DTS (uses system registers / PPIs)

### UART0 (from `zircon.dts`, lines 4460-4463)
| Item | Address | Size | Source |
|---|---:|---:|---|
| UART0 (`serial@11001000`) | `0x11001000` | `0x1000` | `zircon.dts:4460-4463` |

### Display / Watchdog MMIO (from `zircon.dts`)
| Item | Address | Size | Source |
|---|---:|---:|---|
| Watchdog (`watchdog@1c007000`) | `0x1C007000` | `0x100` | `zircon.dts:9465-9467` |
| DISP OVL0 (`disp_ovl@14002000`) | `0x14002000` | `0x1000` (mapped) | `zircon.dts:9749` |
| DISP OVL0_2L (`disp_ovl@14003000`) | `0x14003000` | `0x1000` (mapped) | `zircon.dts:9762` |

### Framebuffer (from DTS + runtime DT / LK)
| Item | Value | Source |
|---|---:|---|
| Framebuffer base | `0xFD91F000` | `zircon.dts:1997-2001` (`mblock-14-framebuffer`) |
| Framebuffer size | `0x26E0000` | `zircon.dts:2000` |
| VRAM size (runtime) | `0x026E0000` | `/proc/device-tree/chosen/atag,videolfb-vramSize` |
| LCM name (runtime) | `n16u_42_02_0a_dsc_vdo_lcm_drv` | `/proc/device-tree/chosen/atag,videolfb` |
| Panel resolution | `1220 x 2712` | project config / panel info |
| Pitch (evidence-backed) | `1248 px` (4992 bytes @ 32bpp) | `lk_a.img` disassembly evidence (1220 width + align-up to 32 px) |

Notes:
- Pixel format PCD is set to `0` (BGR mapping in `SimpleFbDxe.c`: `1 = RGB`, else `BGR`).
- Pitch is evidence-backed, not a formally named struct field proof.

## Reserved Memory (from `zircon.dts` reserved-memory)

All `mblock-*` reserved-memory nodes from DTS are mapped as reserved in `MemoryMapLib.c` to avoid overlap with usable RAM.

Key regions:

| Region | Address | Size | Source |
|---|---:|---:|---|
| BL31 / ATF | `0x48200000` | `0x200000` | `zircon.dts:2054` |
| TEE reserved | `0x70000000` | `0x8800000` | `zircon.dts:1932` |
| TEE SHM | `0x7C400000` | `0x400000` | `zircon.dts:1926` |
| TEE secmem | `0x7C800000` | `0x600000` | `zircon.dts:1938` |
| SCP reserved | `0xBF700000` | `0x500000` | `zircon.dts:1890` |
| SCP share | `0x8F000000` | `0x680000` | `zircon.dts:1884` |
| SSPM reserved | `0x7FD3F000` | `0x280000` | `zircon.dts:1956` |
| Pstore | `0x48090000` | `0xE0000` | `zircon.dts:2066` |
| Minirdump | `0x48170000` | `0x10000` | `zircon.dts:2060` |
| AEE LK | `0x50700000` | `0x800000` | `zircon.dts:2049` |

For the full list, see `Library/MemoryMapLib/MemoryMapLib.c` (all 55 `mblock-*` entries).

## UEFI Memory Map Rules Used

- `Conv/BsData/BsCode` regions are placed only inside `System RAM` (`iomem.txt`).
- `Conv/BsData/BsCode` regions must not overlap any `mblock reserved-memory` node (`zircon.dts`).
- Reserved-memory nodes are mapped as `Reserved`.

Current usable UEFI regions (minimal/safe):

| Region | Address | Size | Type |
|---|---:|---:|---|
| UEFI Stack | `0x40C00000` | `0x40000` | BsData |
| CPU Vectors | `0x40C40000` | `0x10000` | BsCode |
| DXE Heap | `0x40C50000` | `0x3FB0000` | Conv |
| DXE Heap | `0x48402000` | `0x7BFE000` | Conv |
| UEFI FD | `0x50000000` | `0x700000` | BsCode |

FD location is aligned with `Resources/Configs/zircon.toml` (`uefi_fd.base = 0x50000000`, `size = 0x700000`).

## How Addresses Were Collected

1. **Device tree (`zircon.dts`)**
   - Used as the primary source for hardware MMIO addresses (`reg`) and reserved-memory (`mblock-*`).
2. **Kernel iomem (`/proc/iomem`)**
   - Used to verify `System RAM` vs `reserved` ranges before placing UEFI usable memory.
3. **Runtime LK-patched DT (`/proc/device-tree/chosen/atag,videolfb*`)**
   - Used to confirm framebuffer base, VRAM size, and LCM name.
4. **LK image dump (`/dev/block/by-name/lk_a`)**
   - `strings` and disassembly used to check framebuffer-related behavior and pitch alignment evidence.
5. **Binary disassembly check (pitch evidence)**
   - Found repeated `1220` width usage and an align-to-32 routine (`sub #31; and ~0x1f`) in `lk_a.img`.
   - Result: `1220 -> 1248` pixels (32bpp pitch = 4992 bytes).

## Build

From Mu-Silicium root:

```bash
python3 build_uefi.py -d zircon
```

Output image (this fork): `Mu-zircon.img`

## Boot Notes

- Do not flash blindly.
- Prefer `fastboot boot` for testing when supported.
- If `fastboot boot` is not supported, back up the active boot slot before testing.
- Internal storage boot path requires UFS + SCSI + Partition + FAT stack (enabled in this port config).

## Current Limitations

- Framebuffer pitch/pixel format are not fully proven by a complete LK struct definition.
- Memory map is intentionally conservative (safe first, complete later).
- Debug/UART path is not fully wired as a dedicated logging workflow.
- Real hardware boot validation is still required.
