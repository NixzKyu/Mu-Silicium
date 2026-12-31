# Laporan Port Mu-Silicium: Xiaomi Redmi Note 13 Pro+ 5G (`zircon`, MT6886)

Status: Step 1-2 selesai, Step 3 analisis selesai, Step 4 belum dimulai.

## Aturan Keselamatan

- Tidak ada flashing, tidak ada penulisan ke partisi atau data user.
- Boot-chain hanya boleh memakai `ReadBlocks` / `DiskIo->ReadDisk`.
- Dilarang memakai `WriteBlocks`, `EraseBlocks`, `WriteBlocksEx`, `WriteDisk`.
- `ExitBootServices` dan lompat ke kernel hanya setelah verifikasi penuh dan approval user.
- `ZirconUfsDiagDxe` tetap disabled.
- Tidak menyentuh kode keypad, `KeypadDeviceLib`, `KeypadDeviceDxe`, atau PMIF.
- Sumber kebenaran memori/MMIO: `zircon.dts` dan `iomem.txt`, bukan asumsi.

## Status Step

### Step 1 - Debug Output ke Framebuffer

Selesai dan sudah dikonfirmasi user.

- Debug output RELEASE diarahkan ke framebuffer.
- Log runtime GOP ditambahkan di `SimpleFbDxe`.
- Build report mengonfirmasi:
  - `PcdDebugPrintErrorLevel=0x8040104F`
  - `PcdDebugPropertyMask=0x02`
  - `BaseDebugLibSerialPort`
  - `FrameBufferSerialPortLib`

### Step 2 - Fixed Boot Menu

Selesai dan sudah di-build.

- `ZirconBootMenu` dengan enam entry: Android, Recovery, Mass Storage, Shell, Reboot, Power Off.
- `ZirconBootOptionsLib` menggantikan `MsBootOptionsLib` generik.
- Hanya `ZirconBootMenu` yang diregistrasi ke boot order index 0.
- `PcdBootManagerMenuFile` memakai GUID `5A7E3C21-9B4D-4F86-A1E2-7C3D5F6A8B90`.
- Build sukses: `PROGRESS - Success`, `0065 Images Verified`.
- Kandidat image: `Mu-zircon.img` 606208 byte, SHA256 `d390159644ffd42673429cd8a2a4a7f94509f92313739720ec4eb9973c8b967a`.
- `Boot Android` dan `Boot Recovery` masih menampilkan "not implemented yet" dan kembali ke menu tanpa hang.
- `AndroidBootInfo` masih berupa tool read-only untuk inspeksi header/staging, belum melakukan boot.

### Step 3 - Analisis Tabrakan Alamat

Selesai. Tidak ada perubahan kode repo pada step ini.

#### Cara UEFI zircon memetakan memori

- `MemoryMapLib.c` saat ini memiliki 74 descriptor (batas `MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT = 128`).
- `MemoryInitPei.c` membangun HOB resource/allocation dari descriptor lalu memberi daftar yang sama ke `ArmConfigureMmu()`.
- RAM yang tidak ada di `gMemoryDescriptor[]` bukan bagian GCD/memory map UEFI dan tidak dipetakan page table UEFI.
- `AllocatePages(AllocateAddress, ...)` ke alamat seperti `0x60000000` akan gagal, lalu kode lama fallback ke `AllocateAnyPages` di DXE heap. Artinya staging lama tidak benar-benar berada di alamat yang diminta.
- Area Conv/BsData UEFI zircon hanya:
  - Stack `0x40C00000-0x40C3FFFF`
  - CPU Vectors `0x40C40000-0x40C4FFFF`
  - DXE Heap 1 `0x40C50000-0x44BFFFFF`
  - DXE Heap 2 `0x48402000-0x4FFFFFFF`
  - UEFI FD `0x50000000-0x506FFFFF`
  - Reserved mblocks, termasuk `mblock-aee_lk 0x50700000-0x50EFFFFF`.
- Tidak ada descriptor yang mencakup `0x50F00000-0x66EFFFFF`.

#### Tabel tabrakan alamat

| Kandidat | Rentang | Tabrakan |
|---|---|---|
| `kernel_addr` vendor_boot | `0x40000000-0x417E33E8` (compressed) | UEFI Stack `0x40C00000-0x40C3FFFF`, CPU Vectors `0x40C40000-0x40C4FFFF`, DXE Heap 1 `0x40C50000-0x44BFFFFF`; live iomem Kernel code/data/reserved `0x40010000-0x42DFFFFF` (lines 313-315) |
| `dtb_addr`/`tags_addr` vendor_boot | `0x47C80000-0x47CC341F` | live reserved `0x47C80000-0x47CD5FFF` (iomem line 316); dekat hole `0x47FFF000-0x47FFFFFF` (line 317) |
| `ramdisk_addr` vendor_boot | `0x66F00000-0x6AE05FB2` | live reserved `0x66F00000-0x6AE06FFF` (iomem line 325; chosen initrd live `0x66F00000-0x6AE06317`) |
| staging kernel lama | `0x60000000-0x617E33E8` | Bebas reserved DTS/iomem, tetapi di luar UEFI memory map/MMU |
| staging init ramdisk lama | `0x62000000-0x62377FBB` | Di luar UEFI memory map/MMU |
| staging vendor ramdisk lama | `0x62800000-0x6638DFF6` | Di luar UEFI memory map/MMU |
| staging DTB lama | `0x68800000-0x6884341F` | Tabrak live reserved `0x66F00000-0x6AE06FFF` (line 325) + di luar UEFI map |
| scratch lama | `0x68A00000-0x68AFFFFF` | Tabrak live reserved `0x66F00000-0x6AE06FFF` (line 325) + di luar UEFI map |

Catatan: komentar di `MemoryMapLib.c` menyebut iomem line 324 untuk System RAM, padahal aktualnya line 323; line 324 adalah child reserved `50700000-50efffff`.

#### Temuan penting: format kernel

- Kernel `boot_a` adalah raw LZ4 legacy stream (`magic 0x184C2102`), 6 blok, total `0x17E33E9` byte.
- Hasil dekompresi: `0x2D5FA00` byte data dengan header ARM64 Image di offset 0:
  - magic `ARMd` (`0x644D5241`) di `0x38`
  - `text_offset = 0x0`
  - `image_size = 0x2E00000` (46 MiB)
  - `flags = 0xA`: bit 1-2 = 4K page size, bit 3 = 1 (2 MB aligned base boleh di mana saja dalam physical memory 48-bit)
  - SHA256 hasil dekompresi `0x2D5FA00` byte: `0dc73dcb7b296c176b0097471c2ba86f98dab4ccdb03ffdc0db48b614c5b4aa9`
- Dokumentasi boot AArch64 Linux menegaskan kernel tidak menyediakan decompressor sendiri; bootloader wajib mendekompresi `Image.lz4` lalu melompat ke Image hasil dekompresi.
- Bukti silang: live iomem Kernel code/data/reserved `0x40010000-0x42DFFFFF` berakhir tepat di `0x40000000 + 0x2E00000 - 1`, cocok dengan Image 46 MiB yang di-decompress stock bootloader di `0x40000000`.
- Step 4 harus menyediakan decoder LZ4 legacy di UEFI. Di `Mu_Basecore` tidak ditemukan library LZ4 (yang ada hanya LZMA).
- Sisa `image_size - hasil_dekompresi = 0xA0600` byte harus dipastikan nol.

#### Keputusan: relocate, bukan reclaim-before-ExitBootServices

Reclaim alamat stock ditolak karena:

- Kernel stock di `0x40000000` menabrak Stack, CPU Vectors, dan DXE Heap 1 yang sedang dipakai UEFI. Menulis Image 46 MiB ke sana saat UEFI berjalan akan menimpa stack/kode/data UEFI.
- Reclaim setelah `ExitBootServices` butuh trampoline, pindah stack, dan tetap harus menghindari hole live `0x47C80000-0x47CD5FFF` serta `0x66F00000-0x6AE06FFF`. Terlalu rapuh.

#### Layout relocate yang diusulkan

Semua berada di System RAM `0x48402000-0x6FFFFFFF` (iomem line 323), di antara reserved hole `0x50700000-0x50EFFFFF` (line 324 / DTS `mblock-aee_lk`) dan `0x66F00000-0x6AE06FFF` (line 325).

| Fungsi | Alamat | Ukuran window | Catatan |
|---|---|---|---|
| Decompressed kernel Image | `0x51000000-0x53FFFFFF` | 48 MiB | Aktual Image `0x2E00000` = `0x51000000-0x53DFFFFF`; 2 MiB spare; 16 MiB aligned (memenuhi syarat 2 MB aligned, `text_offset=0`) |
| DTB final (patched) | `0x54000000-0x541FFFFF` | 2 MiB | `0x54000000` 2 MiB aligned; DTB aktual `0x433E0` (vb_0) / `0x55C5A` (live), di bawah batas 2 MiB; harus 8-byte aligned |
| Combined initrd final | `0x55000000-0x58FFFFFF` | 64 MiB | Raw vendor+init ramdisk `0x3F05FB3`, page-aligned `0x3F06000` -> `0x58F06000`; ukuran chosen live `0x3F06317` -> `0x58F06317`, masih muat |
| Staging compressed kernel LZ4 | `0x5A000000-0x5BFFFFFF` | 32 MiB | Ukuran `0x17E33E9` -> berakhir `0x5B7E33E9`; dipisah dari output 46 MiB agar dekompresi aman dan bisa diverifikasi sebelum decompress |
| DTB/bootconfig/scratch | `0x5C000000-0x5C3FFFFF` | 4 MiB | Cadangan patch FDT/bootconfig/verifikasi |

Total window payload: `0x51000000-0x5C3FFFFF` = 180 MiB. Sisa ruang sampai `0x66F00000` sekitar 171 MiB.

Verifikasi tambahan:

- Tidak menabrak satu pun `reserved-memory` node di `zircon.dts`; node terdekat hanya `mblock-5-aee_lk 0x50700000-0x50EFFFFF` (line 2049) dan `mblock-25-tee-reserved 0x70000000-0x787FFFFF` (line 1932).
- Tidak menabrak child reserved iomem lines 316-326.
- Kernel, DTB, dan initrd semuanya berada dalam satu 1 GiB-aligned physical window `0x40000000-0x7FFFFFFF`, memenuhi syarat initrd relatif terhadap kernel Image.
- Tidak ada `/memreserve/` di live DTS maupun `vb_0.dtb`.

#### Rencana mapping di UEFI (Step 4)

Tambahkan descriptor di `MemoryMapLib.c`, misalnya:

```c
{"Android Boot Payload", 0x0051000000, 0x00B400000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
```

Efeknya:

- Area ikut dipetakan `ArmConfigureMmu` dengan atribut `WRITE_BACK`, sehingga ReadBlocks/dekompresi/patch DTB/verifikasi di RAM bisa dilakukan dengan MMU UEFI aktif.
- GCD menandainya `Reserv`, jadi DXE tidak akan mengalokasikan area ini.
- Preseden sudah ada: `Display Reserved` dan `UEFI Log Ring` juga descriptor `Reserv` yang ditulis oleh driver UEFI.
- Jumlah descriptor menjadi 75, masih di bawah batas 128.

#### Item yang masih belum pasti (wajib diverifikasi di Step 4)

1. Sumber DTB: `vb_0.dtb` dari `vendor_boot_a` punya `/memory reg = <0x40000000 0x40000000>` (1 GiB) dan tidak punya `linux,initrd-start/end`, sedangkan live `zircon.dts` punya `/memory` 12 GiB dan chosen initrd. Step 4 harus memutuskan patch DTB persisnya berdasarkan `zircon.dts`/iomem dan menunjukkan diff perubahannya.
2. Selisih ukuran initrd `0x3F06317` (chosen live) vs `0x3F05FB3` (raw sum) = `0x364` byte belum jelas asalnya. Window 64 MiB sudah menampung keduanya, tetapi `linux,initrd-end` tidak boleh ditebak.
3. Handoff protocol: sebelum lompat wajib MMU off, DAIF masked, `x0 = alamat DTB (0x54000000)`, `x1=x2=x3=0`, cache dibersihkan ke PoC, DMA quiesced, dan semua CPU di luar area kernel/reserved.
4. Decoder LZ4 legacy belum ada di codebase; perlu implementasi/import di Step 4.
5. `tags_addr`/`dtb_addr` vendor header (`0x47C80000`) akan diabaikan; DTB ditaruh di `0x54000000` dan alamat itu yang dikirim lewat `x0`. Perlu dipastikan tidak ada komponen lain yang masih mengharapkan DTB di `0x47C80000`.

## Audit Step 3

- Diff Step 3: tidak ada perubahan file kode repo (analisis hanya).
- Storage-write audit: tidak ada pemanggilan `WriteBlocks`, `EraseBlocks`, `WriteBlocksEx`, atau `WriteDisk`. Yang terdeteksi hanya komentar di `AndroidBootInfo.c`. Tidak ada `ExitBootServices` di file baru/berubah.
- `ZirconUfsDiagDxe`: tetap dikomentari di `MT6886Pkg.dsc.inc:67`.
- Tidak ada build ulang, tidak ada flashing, tidak ada partisi/data yang disentuh.

## Langkah Berikutnya

Step 4: Boot Android (slot A hardcoded, read-only dari `boot_a`/`vendor_boot_a`/`init_boot_a`) dengan loader yang:

- menambah descriptor payload `Reserv` di `MemoryMapLib.c`,
- membaca header dan blob via ReadBlocks/ReadDisk saja,
- mendekompresi LZ4 legacy ke `0x51000000`,
- menggabungkan ramdisk dan mem-patch DTB sesuai diff yang ditunjukkan,
- memverifikasi penuh di memori sebelum `ExitBootServices`,
- bisa abort tanpa side effect sebelum `ExitBootServices`.
