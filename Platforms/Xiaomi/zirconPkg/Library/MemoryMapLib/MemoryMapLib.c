/*
 * Memory map for Xiaomi zircon (MT6886) - first boot (minimal).
 *
 * ONLY TRUTH SOURCES (cited per entry/group):
 * - zircon.dts (reserved-memory mblock nodes, GIC reg)
 * - iomem.txt  (System RAM / reserved ranges from running device)
 *
 * Rule: No Conv/BsData/BsCode outside "System RAM" or overlapping any
 * mblock reserved-memory node. Unknown values are marked unknown.
 */
#include <Library/MemoryMapLib.h>

STATIC
EFI_MEMORY_REGION_DESCRIPTOR
gMemoryDescriptor[] = {
  // Name, Address, Length, HobOption, ResourceType, ResourceAttribute, MemoryType, ArmAttribute

  /* ---------------- UEFI image / runtime (Conv/BsData/BsCode) ----------------
   * All placed inside System RAM and NOT overlapping any mblock reserved node.
   *
   * System RAM source: iomem.txt line 313: 40000000-4807ffff : System RAM
   * System RAM source: iomem.txt line 324: 48402000-6fffffff : System RAM
   *
   * Mblock boundaries checked (zircon.dts):
   *  mblock-1-aee_debug_kinfo 0x48080000 size 0x10000 (line 2072)  -> outside/after heap
   *  mblock-2-pstore          0x48090000 size 0xe0000 (line 2066)
   *  mblock-3-minirdump       0x48170000 size 0x10000 (line 2060)
   *  mblock-4-BL31-reserved   0x48200000 size 0x200000 (line 2054)
   *  mblock-5-aee_lk          0x50700000 size 0x800000 (line 2049) -> FD ends at 0x50700000
   *  mblock-27-crypto_hw      0x48401000 size 0x1000  (line 1920)
   */
  {"UEFI Stack",         0x0040C00000, 0x00040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"CPU Vectors",        0x0040C40000, 0x00010000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK},
  {"DXE Heap",           0x0040C50000, 0x003FB0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK}, /* 0x40C50000..0x44C00000 (size 0x3FB0000), inside System RAM (iomem.txt 313); ends before reserved hole near 0x47C80000 (iomem.txt 317) */
  {"DXE Heap",           0x0048402000, 0x007BFE000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK}, /* 0x48402000..0x50000000, System RAM (iomem.txt 324), below FD */
  {"UEFI FD",            0x0050000000, 0x00700000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK}, /* config: zircon.toml uefi_fd.base=0x50000000 size=0x700000 */

  /* ---------------- Android boot payload (Step 4, read-only staging) --------
   * Source: iomem.txt 324: 48402000-6fffffff : System RAM.
   * Placed above mblock-aee_lk (zircon.dts 2049: 0x50700000 size 0x800000,
   * ends 0x50F00000) and below mblock-adsp_img (zircon.dts 1813: 0x7A000000).
   * Size 0xB400000 (180 MiB): kernel Image 48MiB @0x51000000, DTB copy 2MiB
   * @0x54000000, combined initrd 64MiB @0x55000000, compressed kernel staging
   * 32MiB @0x5A000000, scratch 4MiB @0x5C000000. No overlap with any mblock.
   * Reserv prevents DXE allocation; runtime loader validates before use.
   */
  {"Linux Payload",      0x0051000000, 0x0B400000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},

  /* ---------------- Reserved (mblock reserved-memory nodes, zircon.dts) ---------------- */
  /* Source: zircon.dts reserved-memory mblock nodes (lines shown). All marked Reserv. */
  {"mblock-aee_kinfo",   0x0048080000, 0x00010000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2072: reg 0x48080000 0x10000 */
  {"mblock-pstore",      0x0048090000, 0x000E0000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2066: reg 0x48090000 0xe0000 */
  {"mblock-minirdump",   0x0048170000, 0x00010000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2060: reg 0x48170000 0x10000 */
  {"mblock-bl31",        0x0048200000, 0x00200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2054: reg 0x48200000 0x200000 */
  {"mblock-crypto_hw",   0x0048401000, 0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1920: reg 0x48401000 0x1000 */
  {"mblock-aee_lk",      0x0050700000, 0x00800000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2049: reg 0x50700000 0x800000 */
  {"mblock-tee-res",     0x0070000000, 0x08800000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1932: reg 0x70000000 0x8800000 */
  {"mblock-adsp_img",    0x007A000000, 0x00C20000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1813: reg 0x7a000000 0xc20000 */
  {"mblock-sspm_ap",     0x007B6F0000, 0x00110000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1752: reg 0x7b6f0000 0x110000 */
  {"mblock-gpueb_sh",    0x007B800000, 0x00200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1758: reg 0x7b800000 0x200000 */
  {"mblock-gpueb",       0x007C200000, 0x00200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1902: reg 0x7c200000 0x200000 */
  {"mblock-tee-shm",     0x007C400000, 0x00400000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1926: reg 0x7c400000 0x400000 */
  {"mblock-tee-secmem",  0x007C800000, 0x00600000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1938: reg 0x7c800000 0x600000 */
  {"mblock-smmu_pgd",    0x007CE00000, 0x02200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1973: reg 0x7ce00000 0x2200000 */
  {"mblock-emi_isu",     0x007F000000, 0x00241000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2019: 0x7f000000..0x7f800000, split for UEFI log */
  {"UEFI Log Ring",      0x007F241000, 0x00010000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* Shared FrameBufferSerialPortLib/MsBootOptionsLib log */
  {"mblock-emi_isu2",    0x007F251000, 0x005AF000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* remainder of zircon.dts 2019: 0x7f000000 0x800000 */
  {"mblock-csffwlog",    0x007F800000, 0x00100000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1764: reg 0x7f800000 0x100000 */
  {"mblock-mcupm",       0x007F900000, 0x00100000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1944: reg 0x7f900000 0x100000 */
  {"mblock-mcupm_dbg",   0x007FA00000, 0x00300000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1950: reg 0x7fa00000 0x300000 */
  {"mblock-sspm-res",    0x007FD3F000, 0x00280000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1956: reg 0x7fd3f000 0x280000 */
  {"mblock-log_store",   0x007FFBF000, 0x00040000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2014: reg 0x7ffbf000 0x40000 */
  {"mblock-emi_mbist",   0x007FFFF000, 0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2025: reg 0x7ffff000 0x1000 */
  {"mblock-mm_ccu",      0x0080000000, 0x00100000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1878: reg 0x80000000 0x100000 */
  {"mblock-consys_emi",  0x0085E00000, 0x00D00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1795: reg 0x85e00000 0xd00000 */
  {"mblock-wifi_dma",    0x0086B00000, 0x01400000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1788: reg 0x86b00000 0x1400000 */
  {"mblock-scp_emi",     0x0087F00000, 0x00020000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1782: reg 0x87f00000 0x20000 */
  {"mblock-ap_md_c",     0x0088000000, 0x04F60000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1837: reg 0x88000000 0x4f60000 */
  {"mblock-ap_md_nc",    0x008E000000, 0x00130000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1896: reg 0x8e000000 0x130000 */
  {"mblock-apu_sapu",    0x008EF00000, 0x00100000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1855: reg 0x8ef00000 0x100000 */
  {"mblock-scp_share",   0x008F000000, 0x00680000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1884: reg 0x8f000000 0x680000 */
  {"mblock-apu_rv_aee",  0x008F680000, 0x00280000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1861: reg 0x8f680000 0x280000 */
  {"mblock-apu_rv_sec",  0x008F900000, 0x00700000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1867: reg 0x8f900000 0x700000 */
  {"mblock-debug_met",   0x009F3FF000, 0x00C00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1776: reg 0x9f3ff000 0xc00000 */
  {"mblock-mvpu_algo",   0x00BDC00000, 0x01B00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1873: reg 0xbdc00000 0x1b00000 */
  {"mblock-vcp",         0x00BD400000, 0x00800000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1807: reg 0xbd400000 0x800000 */
  {"mblock-ccci_tag",    0x00BFDF0000, 0x00010000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1849: reg 0xbfdf0000 0x10000 */
  {"mblock-scp-res",     0x00BF700000, 0x00500000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1890: reg 0xbf700000 0x500000 */
  {"mblock-gz-log",      0x00BFC00000, 0x00041000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1962: reg 0xbfc00000 0x41000 */
  {"mblock-atf-log",     0x00BFE00000, 0x00200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2002: reg 0xbfe00000 0x200000 */
  {"mblock-md_usage0",   0x00D0000000, 0x027B0000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1843: reg 0xd0000000 0x27b0000 */
  {"mblock-md_usage2",   0x00D3000000, 0x00240000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1831: reg 0xd3000000 0x240000 */
  {"mblock-md_usage3",   0x00D4000000, 0x08470000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1825: reg 0xd4000000 0x8470000 */
  {"mblock-md_usage4",   0x00ED6E0000, 0x00920000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1819: reg 0xed6e0000 0x920000 */
  {"mblock-adsp_shared", 0x00F8000000, 0x00530000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1770: reg 0xf8000000 0x530000 */
  {"mblock-dfdsoc_dump", 0x00FD000000, 0x00200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1908: reg 0xfd000000 0x200000 */
  {"mblock-dfdmcu_dump", 0x00FD400000, 0x00280000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1914: reg 0xfd400000 0x280000 */
  {"Display Reserved",   0x00FD91F000, 0x026E0000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN}, /* zircon.dts 1997-2001: reg 0xfd91f000 0x26e0000 */

  /* ABL live DTB handoff region (Step 4). Source: vendor_boot_a header
   * dtb_addr=0x47c80000, dtb_size=0x43420 (275488 bytes); iomem.txt 316:
   * 47c80000-47cd5fff : reserved (0x56000). Live /sys/firmware/fdt matches
   * zircon.dtb (351322 bytes) and fits in this hole. BootShim does not copy
   * over this address (FD is 0x50000000..0x50700000). Reserv prevents DXE
   * allocation and ensures MMU maps it; loader validates FDT magic/size
   * at runtime and aborts if invalid (no /dev/mem proof in UEFI context). */
  {"ABL DTB Reserved",   0x0047C80000, 0x00056000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},

  {"mblock-dramc-rk0",   0x01BFFFE000, 0x00002000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2037: reg 0x1bfffe000 0x2000 */
  {"mblock-unmap2",      0x0326E00000, 0x00200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1967: reg 0x326e00000 0x200000 */
  {"mblock-gz",          0x0327200000, 0x00C00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1979: reg 0x327200000 0xc00000 */
  {"mblock-me_cmdq",     0x0327E00000, 0x00100000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1985: reg 0x327e00000 0x100000 */
  {"mblock-crypto_smem", 0x0327FFC000, 0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2043: reg 0x327ffc000 0x1000 */
  {"mblock-audio_btcvsd",0x0327FFD000, 0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 1991: reg 0x327ffd000 0x1000 */
  {"mblock-sec_booker",  0x0327FFE000, 0x18000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2008: reg 0x327ffe000 0x18000000 */
  {"mblock-dramc-rk1",   0x033FFFE000, 0x00002000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, /* zircon.dts 2031: reg 0x33fffe000 0x2000 */

  /* ---------------- MMIO (not Conv/BsData/BsCode) ----------------
   * GIC source: zircon.dts line 387: reg = <0x00 0x0c400000 0x00 0x40000 0x00 0x0c440000 0x00 0x200000>
   * ArchTimer: zircon.dts line 1653-1660 (arm,armv8-timer; no MMIO reg, uses CPU system registers/PPIs) => no MMIO mapping.
   * UART0 source: zircon.dts line 4460-4463: serial@11001000 reg = <0x00 0x11001000 0x00 0x1000>
   * Watchdog source: zircon.dts line 9465-9467: watchdog@1c007000 reg = <0x00 0x1c007000 0x00 0x100>
   * Display OVL source: zircon.dts line 9749: disp_ovl@14002000; line 9762: disp_ovl@14003000
   * Other MMIO addresses: unknown / not sourced from DTS+iomem in this pass.
   */
  {"GIC Distributor",    0x000C400000, 0x000040000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dts 387 */
  {"GIC Redistributors", 0x000C440000, 0x00200000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dts 387 */
  {"UART0",              0x0011001000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dts 4460-4463 */
  {"WatchDog Timer",     0x001C007000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dts 9465-9467 */
  {"Display OVL0",       0x0014002000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dts 9749 */
  {"Display OVL0_2L",    0x0014003000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dts 9762 */

  /* MMIO for enabled peripherals (addresses from zircon.dsc PCDs / DTS names in comments). */
  {"KPD Keypad",         0x001C00E000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dsc PcdKeypadBase=0x1c00e000 (kp@1c00e000) */
  {"SPMI PMIF",          0x001C804000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dsc PcdPmifBase=0x1c804000 (spmi@1c804000) */
  {"USB XHCI/SSUSB",     0x0011200000, 0x000010000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* xhci@11200000(0x1000) + ssusb@11201000(0x2e00,ippc@11203e00); PcdXhciBase/PcdIppcBase */
  {"USB U2 PHY",         0x0011E40000, 0x000010000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dsc PcdU2PhyBase=0x11e40000 */
  {"I2C5 (MT6375)",      0x0011280000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dsc PcdI2cBase=0x11280000 */
  {"PERICFG AO",         0x0011036000, 0x000001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* zircon.dsc PcdPericfgAoBase=0x11036000 */
  {"UFS Host",           0x00112B0000, 0x00003000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE}, /* vendor_boot_a DTB (fdtdump vb_0.dtb): ufshci@112b0000 reg=<0x0 0x112b0000 0x0 0x2300>; mapped 0x3000 (page-aligned cover) */
};

VOID
GetMemoryMap (
  OUT EFI_MEMORY_REGION_DESCRIPTOR **MemoryDescriptor,
  OUT UINT8                         *MemoryDescriptorCount)
{
  *MemoryDescriptor      = gMemoryDescriptor;
  *MemoryDescriptorCount = ARRAY_SIZE (gMemoryDescriptor);
}
