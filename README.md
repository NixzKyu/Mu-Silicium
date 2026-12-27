# Mu-Silicium (MT6886 / zircon)

Project Silicium UEFI port for **Xiaomi Redmi Note 13 Pro+ 5G**.

- Device: Xiaomi Redmi Note 13 Pro+ 5G
- Codename: `zircon`
- SoC: MediaTek **MT6886** (Dimensity 7200-Ultra)
- Model (global): `23090RA98G`
- Panel: `n16u-42-02-0a-dsc-vdo` (1220 x 2712)

> Status: early bring-up. The image builds, but hardware boot/functionality is not fully validated yet.

## What this repository is

This repository is a device-focused Mu-Silicium port for `zircon` (MT6886). It contains the platform package, MT6886 silicon wiring, and a minimal memory/ACPI/framebuffer configuration for first UEFI bring-up.

Detailed device notes (addresses, DTS/iomem sources, and how addresses were collected): [`Platforms/Xiaomi/zirconPkg/README.md`](Platforms/Xiaomi/zirconPkg/README.md).

## Key bring-up notes

- GIC (from `zircon.dts`): Distributor `0x0C400000` (`0x40000`), Redistributor `0x0C440000` (`0x200000`).
- Framebuffer (from DTS/runtime evidence): base `0xFD91F000`, size `0x26E0000`, panel `1220x2712`, pitch evidence `1248 px` (32bpp).
- UART0 (DTS): `0x11001000` (`0x1000`).
- UEFI FD (config): base `0x50000000`, size `0x700000` (`Resources/Configs/zircon.toml`).
- Memory map: usable `Conv/BsData/BsCode` regions are placed only inside `System RAM` and do not overlap `mblock reserved-memory` nodes.

## Build

From the Mu-Silicium root:

```bash
python3 build_uefi.py -d zircon
```

The build produces `Mu-zircon.img` (UEFI payload packaged as an Android boot image for test flashing).

## Resources

- [Device README (zircon)](Platforms/Xiaomi/zirconPkg/README.md)
- [Building](Building.md)
- [Project Silicium Guides](https://github.com/Project-Silicium/Guides/blob/main/README.md)

## Credits

- [Microsoft](https://github.com/microsoft/) for [Project Mu](https://microsoft.github.io/mu/).
- [WOA-Project](https://github.com/WOA-Project/) for [mu_andromeda_platforms](https://github.com/WOA-Project/mu_andromeda_platforms/) (base/reference).
- [Project Aloha](https://github.com/Project-Aloha/) for [mu_aloha_platforms](https://github.com/Project-Aloha/mu_aloha_platforms/) (SoC reference).
- [mytiantian001/Mu-Silicium](https://github.com/mytiantian001/Mu-Silicium) (MTK Mu-Silicium base used for this port).

## License

Most code is licensed under BSD-2-Clause unless noted otherwise. Drivers/applications/libraries under `GPLDrivers`, `GPLApplications`, and `GPLLibrary` follow their respective GPL licenses.
