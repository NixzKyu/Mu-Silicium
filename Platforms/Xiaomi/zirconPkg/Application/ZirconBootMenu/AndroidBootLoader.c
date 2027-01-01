/** @file
  Read-only Android GKI v4 boot loader for zircon (MT6886).

  Step 4: hardcoded slot A, no slot-select UI.
  TODO(step 6): add slot-select UI (A/B/current) and pass selected slot.

  SAFETY / READ-ONLY:
  - Reads partitions ONLY via BlockIo->ReadBlocks / DiskIo->ReadDisk.
  - NEVER calls WriteBlocks, EraseBlocks, WriteBlocksEx, DiskIo->WriteDisk,
    or any filesystem/partition write API.
  - No ExitBootServices / kernel jump before full in-memory verification and
    explicit on-device confirmation (Power=continue, VolUp/Down=abort).
  - Before ExitBootServices there are zero side effects on storage.

  Sources (no guessing):
  - vendor_boot_a header (captured): kernel_addr=0x40000000, ramdisk_addr=0x66f00000,
    dtb_addr=0x47c80000, page_size=4096, header_version=4.
  - iomem.txt: 47c80000-47cd5fff reserved (ABL DTB), 48402000-6fffffff System RAM.
  - zircon.dts: mblock-aee_lk 0x50700000 size 0x800000 (ends 0x50F00000).
  - Live /proc/bootconfig captured to live_bootconfig.txt (slot _a, verified SHA256).
  - Linux v5.15 bootconfig trailer: [bootconfig][pad4][u32 size][u32 csum][#BOOTCONFIG\n].

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include "AndroidBootLoader.h"

#include <Uefi.h>
#include <Guid/Fdt.h>
#include <Library/ArmLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>

/* -------------------------------------------------------------------------- */
/* Fixed payload window (MemoryMapLib Reserv: 0x51000000, 0xB400000).         */
/* All inside System RAM (iomem 48402000-6fffffff), above mblock-aee_lk.      */
/* -------------------------------------------------------------------------- */
#define ZR_PAYLOAD_BASE          0x51000000ULL
#define ZR_PAYLOAD_SIZE          0x0B400000ULL

#define ZR_KERNEL_ADDR           0x51000000ULL  /* decompressed ARM64 Image */
#define ZR_KERNEL_MAX_SIZE       0x03000000ULL  /* 48 MiB window */

#define ZR_DTB_ADDR              0x54000000ULL  /* working DTB copy */
#define ZR_DTB_MAX_SIZE          0x00200000ULL  /* 2 MiB */

#define ZR_INITRD_ADDR           0x55000000ULL  /* combined vendor+init+bootconfig */
#define ZR_INITRD_MAX_SIZE       0x04000000ULL  /* 64 MiB */

#define ZR_KERNEL_COMP_ADDR      0x5A000000ULL  /* compressed kernel staging */
#define ZR_KERNEL_COMP_MAX_SIZE  0x02000000ULL  /* 32 MiB */

#define ZR_SCRATCH_ADDR          0x5C000000ULL
#define ZR_SCRATCH_MAX_SIZE      0x00400000ULL

/* ABL live DTB source (iomem reserved 47c80000-47cd5fff). Read-only source. */
#define ZR_ABL_DTB_ADDR          0x47C80000ULL
#define ZR_ABL_DTB_RESERVED_SIZE 0x00056000ULL

#define ZR_ARM64_IMAGE_MAGIC     0x644D5241U /* "ARM\x64" little-endian */

#pragma pack(1)
typedef struct {
  UINT8   Magic[8];        /* "ANDROID!" */
  UINT32  KernelSize;
  UINT32  RamdiskSize;
  UINT32  OsVersion;
  UINT32  HeaderSize;
  UINT32  Reserved[4];
  UINT32  HeaderVersion;
  UINT8   Cmdline[1536];
  UINT32  SignatureSize;
} ANDROID_BOOTIMG_HEADER_V4;

typedef struct {
  UINT8   Magic[8];        /* "VNDRBOOT" */
  UINT32  HeaderVersion;
  UINT32  PageSize;
  UINT32  KernelAddr;      /* unused for v4 GKI load address decision */
  UINT32  RamdiskAddr;     /* unused; we relocate */
  UINT32  VendorRamdiskSize;
  UINT8   Cmdline[2048];
  UINT32  TagsAddr;
  UINT8   Name[16];
  UINT32  HeaderSize;
  UINT32  DtbSize;
  UINT64  DtbAddr;         /* ABL DTB handoff addr (0x47c80000 on zircon) */
  UINT32  VendorRamdiskTableSize;
  UINT32  VendorRamdiskTableEntryNum;
  UINT32  VendorRamdiskTableEntrySize;
  UINT32  BootconfigSize;
} VENDOR_BOOTIMG_HEADER_V4;

typedef struct {
  UINT32 RamdiskSize;
  UINT32 RamdiskOffset;
  UINT32 RamdiskType;
  UINT8  RamdiskName[32];
  UINT8  BoardId[16][16];
} VENDOR_RAMDISK_TABLE_ENTRY_V4;

typedef struct {
  UINT8  TypeGuid[16];
  UINT8  UniqueGuid[16];
  UINT64 FirstLba;
  UINT64 LastLba;
  UINT64 Attributes;
  CHAR16 Name[36];
} GPT_ENTRY;
#pragma pack()

typedef struct {
  EFI_BLOCK_IO_PROTOCOL  *BlockIo;
  EFI_DISK_IO_PROTOCOL   *DiskIo;
  UINT32                  BlockSize;
  UINT64                  StartLba;
  UINT64                  EndLba;
} PARTITION_CTX;

/* -------------------------------------------------------------------------- */
/* Live bootconfig captured from /proc/bootconfig on zircon (slot _a).        */
/* Source file: /data/data/com.termux/files/home/prsi/live_bootconfig.txt     */
/* Normalization (verified): remove '"', replace ' = ' with '=', drop final \n */
/* Size=848 bytes, sum32=0x1305f, SHA256=                                     */
/* 2d694964b4b5fbb9dde53171f0a3f57d57bc9c8d4c6be62a14ef5bf41714222d          */
/* TODO(step 6): derive slot-specific bootconfig instead of hardcoded _a.     */
/* -------------------------------------------------------------------------- */
STATIC CONST CHAR8 mBootconfig[] =
  "androidboot.hardware=mt6886\n"
  "androidboot.boot_devices=bootdevice, soc/112b0000.ufshci, 112b0000.ufshci\n"
  "androidboot.oled_wp=007007120af5\n"
  "androidboot.rsc=GL\n"
  "androidboot.verifiedbootstate=orange\n"
  "androidboot.force_normal_boot=1\n"
  "androidboot.atm=enable\n"
  "androidboot.meta_log_disable=0\n"
  "androidboot.usbconfig=3\n"
  "androidboot.slot_suffix=_a\n"
  "androidboot.serialno=I7NBFATWJ7KZINWS\n"
  "androidboot.dtb_idx=0\n"
  "androidboot.dtbo_idx=0\n"
  "androidboot.factorybuild=1\n"
  "androidboot.selinux=permissive\n"
  "androidboot.rpmblock_enabled=true\n"
  "androidboot.hwc=GL\n"
  "androidboot.hwlevel=MP\n"
  "androidboot.hwversion=3.19.0\n"
  "androidboot.secureboot=1\n"
  "androidboot.dp=0x20\n"
  "androidboot.cpusegment=0x1\n"
  "androidboot.chipid=0xb305de80344bae9c66a48d5a7136739e\n"
  "androidboot.cpuid=0xb305de80344bae9c66a48d5a7136739e1a1809a320a8071323a5d2eb\n"
  "androidboot.product.hardware.sku=zircon\n"
  "androidboot.bootreason=PowerKey";

#define ZR_BOOTCONFIG_SIZE  (sizeof(mBootconfig) - 1) /* 848 */
#define ZR_BOOTCONFIG_SUM32 0x1305fU

STATIC CONST CHAR8 mBootconfigMagic[12] = { '#','B','O','O','T','C','O','N','F','I','G','\n' };

STATIC
UINT32
BootconfigChecksum32 (
  IN CONST VOID  *Data,
  IN UINTN       Size
  )
{
  CONST UINT8 *B = (CONST UINT8 *)Data;
  UINT32 Sum = 0;
  UINTN i;
  for (i = 0; i < Size; i++) {
    Sum += B[i];
  }
  return Sum;
}

STATIC
BOOLEAN
AsciiNameEq (
  IN CONST CHAR16  *A,
  IN CONST CHAR16  *B
  )
{
  while (*A != L'\0' && *B != L'\0') {
    if (*A != *B) {
      return FALSE;
    }
    A++;
    B++;
  }
  return (*A == L'\0' && *B == L'\0');
}

STATIC
EFI_STATUS
ReadDiskRO (
  IN  PARTITION_CTX  *Ctx,
  IN  UINT64         Offset,
  IN  UINTN          Size,
  OUT VOID           *Buffer
  )
{
  /* READ ONLY: only DiskIo->ReadDisk / BlockIo->ReadBlocks. */
  if (Ctx->DiskIo != NULL) {
    return Ctx->DiskIo->ReadDisk (Ctx->DiskIo, Ctx->BlockIo->Media->MediaId, Offset, Size, Buffer);
  }

  {
    UINT32 BlockSize = Ctx->BlockSize;
    UINT64 Lba = Offset / BlockSize;
    UINTN  Off = (UINTN)(Offset % BlockSize);
    UINTN  BufSize = ((Off + Size + BlockSize - 1) / BlockSize) * BlockSize;
    UINT8  *Tmp;
    EFI_STATUS Status;

    Tmp = AllocatePages (EFI_SIZE_TO_PAGES (BufSize));
    if (Tmp == NULL) {
      return EFI_OUT_OF_RESOURCES;
    }
    Status = Ctx->BlockIo->ReadBlocks (Ctx->BlockIo, Ctx->BlockIo->Media->MediaId, Lba, BufSize, Tmp);
    if (!EFI_ERROR (Status)) {
      CopyMem (Buffer, Tmp + Off, Size);
    }
    FreePages (Tmp, EFI_SIZE_TO_PAGES (BufSize));
    return Status;
  }
}

STATIC
EFI_STATUS
FindPartitionByName (
  IN  CONST CHAR16    *TargetName,
  OUT PARTITION_CTX   *OutCtx
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN i;

  ZeroMem (OutCtx, sizeof (*OutCtx));

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (i = 0; i < Count; i++) {
    EFI_BLOCK_IO_PROTOCOL *BlockIo = NULL;
    EFI_DISK_IO_PROTOCOL  *DiskIo  = NULL;
    UINT8  Hdr[512];
    UINT64 PartEntryLba;
    UINT32 NumEntries;
    UINT32 EntrySize;
    UINT8  *Entries;
    UINTN  e;
    PARTITION_CTX Ctx;

    Status = gBS->HandleProtocol (Handles[i], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo);
    if (EFI_ERROR (Status) || BlockIo == NULL || !BlockIo->Media->MediaPresent || BlockIo->Media->BlockSize < 512) {
      continue;
    }
    gBS->HandleProtocol (Handles[i], &gEfiDiskIoProtocolGuid, (VOID **)&DiskIo);

    Ctx.BlockIo = BlockIo;
    Ctx.DiskIo = DiskIo;
    Ctx.BlockSize = BlockIo->Media->BlockSize;

    Status = ReadDiskRO (&Ctx, Ctx.BlockSize /* LBA1 */, 512, Hdr);
    if (EFI_ERROR (Status) || CompareMem (Hdr, "EFI PART", 8) != 0) {
      continue;
    }

    CopyMem (&PartEntryLba, Hdr + 72, sizeof (UINT64));
    CopyMem (&NumEntries,   Hdr + 80, sizeof (UINT32));
    CopyMem (&EntrySize,    Hdr + 84, sizeof (UINT32));
    if (EntrySize < sizeof (GPT_ENTRY) || EntrySize > 1024 || NumEntries == 0 || NumEntries > 512) {
      continue;
    }

    Entries = AllocateZeroPool ((UINTN)NumEntries * EntrySize);
    if (Entries == NULL) {
      continue;
    }

    Status = ReadDiskRO (&Ctx, PartEntryLba * Ctx.BlockSize, (UINTN)NumEntries * EntrySize, Entries);
    if (EFI_ERROR (Status)) {
      FreePool (Entries);
      continue;
    }

    for (e = 0; e < NumEntries; e++) {
      GPT_ENTRY *Ent = (GPT_ENTRY *)(Entries + e * EntrySize);
      BOOLEAN AllZero = TRUE;
      UINTN b;
      for (b = 0; b < 16; b++) {
        if (Ent->TypeGuid[b] != 0) { AllZero = FALSE; break; }
      }
      if (AllZero) {
        continue;
      }
      if (AsciiNameEq (Ent->Name, TargetName)) {
        OutCtx->BlockIo = BlockIo;
        OutCtx->DiskIo = DiskIo;
        OutCtx->BlockSize = Ctx.BlockSize;
        OutCtx->StartLba = Ent->FirstLba;
        OutCtx->EndLba = Ent->LastLba;
        FreePool (Entries);
        FreePool (Handles);
        return EFI_SUCCESS;
      }
    }
    FreePool (Entries);
  }

  if (Handles != NULL) {
    FreePool (Handles);
  }
  return EFI_NOT_FOUND;
}

STATIC
UINTN
AlignUpU64 (
  IN UINTN  Value,
  IN UINTN  Align
  )
{
  return (Value + Align - 1) & ~(Align - 1);
}

/* -------------------------------------------------------------------------- */
/* Minimal LZ4 legacy-frame decoder (read-only, bounds-checked).              */
/* Supports legacy magic 0x184C2102 and raw LZ4 blocks as used by zircon      */
/* boot_a kernel (verified decompression in REPORT context).                  */
/* -------------------------------------------------------------------------- */
#define LZ4_LEGACY_MAGIC 0x184C2102U

STATIC
EFI_STATUS
Lz4DecompressBlock (
  IN  CONST UINT8  *Src,
  IN  UINTN        SrcSize,
  OUT UINT8        *Dst,
  IN  UINTN        DstCapacity,
  OUT UINTN        *DstSize
  )
{
  UINTN Ip = 0;
  UINTN Op = 0;

  while (Ip < SrcSize) {
    UINT8 Token;
    UINTN LitLen;
    UINTN MatchLen;
    UINTN Offset;

    Token = Src[Ip++];
    LitLen = (UINTN)(Token >> 4);
    if (LitLen == 15) {
      UINT8 S;
      do {
        if (Ip >= SrcSize) { return EFI_COMPROMISED_DATA; }
        S = Src[Ip++];
        if (LitLen > MAX_UINTN - S) { return EFI_COMPROMISED_DATA; }
        LitLen += S;
      } while (S == 255);
    }

    if (LitLen > SrcSize - Ip || LitLen > DstCapacity - Op) {
      return EFI_COMPROMISED_DATA;
    }
    if (LitLen > 0) {
      CopyMem (Dst + Op, Src + Ip, LitLen);
      Ip += LitLen;
      Op += LitLen;
    }

    if (Ip >= SrcSize) {
      break; /* end of block */
    }

    if (Ip + 2 > SrcSize) {
      return EFI_COMPROMISED_DATA;
    }
    Offset = (UINTN)Src[Ip] | ((UINTN)Src[Ip + 1] << 8);
    Ip += 2;
    if (Offset == 0 || Offset > Op) {
      return EFI_COMPROMISED_DATA;
    }

    MatchLen = (UINTN)(Token & 0x0F);
    if (MatchLen == 15) {
      UINT8 S;
      do {
        if (Ip >= SrcSize) { return EFI_COMPROMISED_DATA; }
        S = Src[Ip++];
        if (MatchLen > MAX_UINTN - S) { return EFI_COMPROMISED_DATA; }
        MatchLen += S;
      } while (S == 255);
    }
    MatchLen += 4;

    if (MatchLen > DstCapacity - Op) {
      return EFI_COMPROMISED_DATA;
    }

    /* Copy match (may overlap). */
    {
      UINTN i;
      for (i = 0; i < MatchLen; i++) {
        Dst[Op + i] = Dst[Op - Offset + i];
      }
      Op += MatchLen;
    }
  }

  *DstSize = Op;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
Lz4DecompressLegacyFrame (
  IN  CONST UINT8  *Src,
  IN  UINTN        SrcSize,
  OUT UINT8        *Dst,
  IN  UINTN        DstCapacity,
  OUT UINTN        *DstSize
  )
{
  UINTN Ip = 0;
  UINTN Op = 0;
  UINT32 Magic;

  if (SrcSize < 4) {
    return EFI_COMPROMISED_DATA;
  }
  CopyMem (&Magic, Src, sizeof (Magic));
  if (Magic != LZ4_LEGACY_MAGIC) {
    return EFI_UNSUPPORTED;
  }
  Ip = 4;

  while (Ip < SrcSize) {
    UINT32 BlockSize;
    UINTN  OutSize;
    EFI_STATUS Status;

    if (Ip + 4 > SrcSize) {
      return EFI_COMPROMISED_DATA;
    }
    CopyMem (&BlockSize, Src + Ip, sizeof (BlockSize));
    Ip += 4;
    if (BlockSize == 0) {
      break;
    }
    if ((BlockSize & 0x80000000U) != 0) {
      /* Uncompressed block (rare in our case) */
      BlockSize &= 0x7FFFFFFFU;
      if ((UINTN)BlockSize > SrcSize - Ip || (UINTN)BlockSize > DstCapacity - Op) {
        return EFI_COMPROMISED_DATA;
      }
      CopyMem (Dst + Op, Src + Ip, BlockSize);
      Ip += BlockSize;
      Op += BlockSize;
      continue;
    }
    if ((UINTN)BlockSize > SrcSize - Ip) {
      return EFI_COMPROMISED_DATA;
    }

    Status = Lz4DecompressBlock (Src + Ip, (UINTN)BlockSize, Dst + Op, DstCapacity - Op, &OutSize);
    if (EFI_ERROR (Status)) {
      return Status;
    }
    Ip += BlockSize;
    Op += OutSize;
  }

  *DstSize = Op;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
WaitConfirmOrAbort (
  OUT BOOLEAN  *Confirmed
  )
{
  EFI_INPUT_KEY Key;
  UINTN Index;

  *Confirmed = FALSE;
  Print (L"\nPress Power (Enter) to CONTINUE, Vol Up/Down to ABORT.\n");
  for (;;) {
    EFI_STATUS Status = gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index);
    if (EFI_ERROR (Status)) {
      return Status;
    }
    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
    if (EFI_ERROR (Status)) {
      continue;
    }
    if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
      *Confirmed = TRUE;
      return EFI_SUCCESS;
    }
    if (Key.ScanCode == SCAN_UP || Key.ScanCode == SCAN_DOWN || Key.ScanCode == SCAN_ESC) {
      *Confirmed = FALSE;
      return EFI_SUCCESS;
    }
  }
}

STATIC
VOID
PrintHexPreview (
  IN CONST VOID  *Data,
  IN UINTN       Size
  )
{
  CONST UINT8 *B = (CONST UINT8 *)Data;
  UINTN N = Size < 16 ? Size : 16;
  UINTN i;
  Print (L"  first %u bytes:", (UINT32)N);
  for (i = 0; i < N; i++) {
    Print (L" %02x", B[i]);
  }
  Print (L"\n");
}

STATIC
EFI_STATUS
ZrReadPartitionRange (
  IN  PARTITION_CTX  *Ctx,
  IN  UINT64         OffsetInPartition,
  IN  UINTN          Size,
  OUT VOID           *Buffer,
  IN  CONST CHAR16   *Name
  )
{
  UINT64 Src;
  UINT64 End;

  if (Size == 0) {
    return EFI_INVALID_PARAMETER;
  }
  if (Ctx->BlockSize == 0) {
    return EFI_INVALID_PARAMETER;
  }

  Src = (Ctx->StartLba * (UINT64)Ctx->BlockSize) + OffsetInPartition;
  End = Src + Size;

  /* Bounds: partition end LBA is inclusive. */
  if ((End / Ctx->BlockSize) > (Ctx->EndLba + 1)) {
    Print (L"[ERR] %s read exceeds partition bounds\n", Name);
    return EFI_BAD_BUFFER_SIZE;
  }

  Print (L"  %s: lba %lu..%lu bytes=%lu -> 0x%lx\n",
         Name,
         (UINT64)(Src / Ctx->BlockSize),
         (UINT64)((End + Ctx->BlockSize - 1) / Ctx->BlockSize),
         (UINT64)Size,
         (UINT64)(UINTN)Buffer);

  return ReadDiskRO (Ctx, Src, Size, Buffer);
}

/* Final handoff: x0=DTB, x1-x3=0. Must be called after ExitBootServices and
 * after ArmDisableCachesAndMmu(). Identity-mapped physical addresses only. */
STATIC
VOID
EFIAPI
JumpToKernelAArch64 (
  IN UINTN  KernelEntry,
  IN UINTN  DtbAddress
  )
{
  __asm__ volatile (
    "mov x4, %0\n\t"
    "mov x0, %1\n\t"
    "mov x1, xzr\n\t"
    "mov x2, xzr\n\t"
    "mov x3, xzr\n\t"
    "br  x4\n\t"
    :
    : "r"(KernelEntry), "r"(DtbAddress)
    : "x0", "x1", "x2", "x3", "x4", "memory"
  );

  for (;;) {
    __asm__ volatile ("wfi");
  }
}

EFI_STATUS
BootAndroidSlot (
  IN EFI_HANDLE       ImageHandle,
  IN CHAR16           Slot,
  IN ZIRCON_BOOT_MODE Mode
  )
{
  EFI_STATUS Status;
  PARTITION_CTX BootCtx;
  PARTITION_CTX VendorCtx;
  PARTITION_CTX InitCtx;
  ANDROID_BOOTIMG_HEADER_V4 BootHdr;
  VENDOR_BOOTIMG_HEADER_V4  VendorHdr;
  ANDROID_BOOTIMG_HEADER_V4 InitHdr;
  UINT64 VendorRamdiskOff;
  UINT64 VendorDtbOff;
  UINT64 VendorRamdiskTableOff;
  UINT64 BootKernelOff;
  UINT64 InitRamdiskOff;
  UINTN  KernelCompressedSize;
  UINTN  VendorRamdiskSize;
  UINTN  InitRamdiskSize;
  UINTN  DtbSize;
  UINTN  CombinedInitrdSize;
  UINTN  BootconfigAppendSize;
  UINTN  DecompressedKernelSize;
  UINT8  *KernelComp;
  UINT8  *KernelDst;
  UINT8  *DtbDst;
  UINT8  *InitrdDst;
  UINT8  *AblDtbSrc;
  UINT32 BootconfigSizeField;
  UINT32 BootconfigChecksum;
  CHAR8  *BootconfigBuf;
  BOOLEAN Confirmed;
  UINTN  MapKey;
  UINTN  MapSize;
  UINTN  DescSize;
  UINT32 DescVer;
  EFI_MEMORY_DESCRIPTOR *Map;
  INT32  DtbNode;
  INT32  DtbErr;
  UINT64 NewInitrdEnd;
  UINT64 ReadBackStart;
  UINT64 ReadBackEnd;
  CONST FDT_PROPERTY *Prop;
  INT32  PropLen;

  (VOID)ImageHandle;

  if (Slot != L'a' && Slot != L'b') {
    Print (L"[ERR] invalid slot '%c'\n", Slot);
    return EFI_INVALID_PARAMETER;
  }

  Print (L"\n=== Zircon Android/Recovery Boot (READ-ONLY) ===\n");
  Print (L"Mode: %s\n", (Mode == ZIRCON_BOOT_MODE_RECOVERY) ? L"Recovery" : L"Android");
  Print (L"Slot: %c (selected by user). TODO(step 6): detect active/current slot marker.\n", Slot);
  Print (L"Policy: ReadBlocks/ReadDisk only. No writes. No EBS/jump before verify+confirm.\n\n");

  /* --- Sanity: bootconfig constant --- */
  if (ZR_BOOTCONFIG_SIZE != 848) {
    Print (L"[ERR] embedded bootconfig size mismatch: %u\n", (UINT32)ZR_BOOTCONFIG_SIZE);
    return EFI_INVALID_PARAMETER;
  }
  /* Bootconfig captured from live slot _a. For slot B we patch only
   * androidboot.slot_suffix in RAM (same length). TODO: per-slot capture. */
  BootconfigBuf = AllocateCopyPool (ZR_BOOTCONFIG_SIZE, mBootconfig);
  if (BootconfigBuf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }
  {
    CHAR8 *Needle = AsciiStrStr (BootconfigBuf, "androidboot.slot_suffix=_a");
    if (Needle == NULL) {
      Print (L"[ERR] embedded bootconfig slot_suffix marker missing\n");
      FreePool (BootconfigBuf);
      return EFI_COMPROMISED_DATA;
    }
    if (Slot == L'b') {
      /* "androidboot.slot_suffix=" is 24 chars, then "_a" => index 25 is 'a' */
      Needle[25] = 'b';
      Print (L"[WARN] using slot_a bootconfig with patched slot_suffix=_b (bring-up shortcut)\n");
    } else {
      Print (L"[INFO] using embedded slot_a bootconfig (slot_suffix=_a)\n");
    }

    /* Recovery mode: zircon has no separate recovery partition in fstab
     * (fstab.mt6886 shows boot/init_boot/vendor_boot slotselect but no
     * recovery_a/b). Vendor ramdisk contains init.recovery.mt6886.rc.
     * We boot same GKI images but patch bootconfig in RAM to request
     * recovery-mode boot. This is RAM-only, no partition write.
     * Evidence-based but still bring-up: verify on device. */
    if (Mode == ZIRCON_BOOT_MODE_RECOVERY) {
      CHAR8 *Fn = AsciiStrStr (BootconfigBuf, "androidboot.force_normal_boot=1");
      if (Fn != NULL) {
        Fn[30] = '0'; /* ...boot=1 -> ...boot=0 */
        Print (L"[INFO] recovery mode: patched androidboot.force_normal_boot=0 (RAM only)\n");
      } else {
        Print (L"[WARN] force_normal_boot flag not found; recovery mode patch skipped\n");
      }
    }
  }
  BootconfigChecksum = BootconfigChecksum32 (BootconfigBuf, ZR_BOOTCONFIG_SIZE);
  BootconfigSizeField = (UINT32)ZR_BOOTCONFIG_SIZE; /* no padding, 848%4==0 */

  /* --- Find partitions (read-only GPT scan) --- */
  {
    CHAR16 BootName[32];
    CHAR16 VendorName[32];
    CHAR16 InitName[32];
    UnicodeSPrint (BootName, sizeof (BootName), L"boot_%c", Slot);
    UnicodeSPrint (VendorName, sizeof (VendorName), L"vendor_boot_%c", Slot);
    UnicodeSPrint (InitName, sizeof (InitName), L"init_boot_%c", Slot);

    Status = FindPartitionByName (BootName, &BootCtx);
    if (EFI_ERROR (Status)) { Print (L"[ERR] %s not found: %r\n", BootName, Status); return Status; }
    Status = FindPartitionByName (VendorName, &VendorCtx);
    if (EFI_ERROR (Status)) { Print (L"[ERR] %s not found: %r\n", VendorName, Status); return Status; }
    Status = FindPartitionByName (InitName, &InitCtx);
    if (EFI_ERROR (Status)) { Print (L"[ERR] %s not found: %r\n", InitName, Status); return Status; }

    Print (L"[OK] %s        LBA %lu..%lu bs=%u\n", BootName, BootCtx.StartLba, BootCtx.EndLba, BootCtx.BlockSize);
    Print (L"[OK] %s LBA %lu..%lu bs=%u\n", VendorName, VendorCtx.StartLba, VendorCtx.EndLba, VendorCtx.BlockSize);
    Print (L"[OK] %s   LBA %lu..%lu bs=%u\n", InitName, InitCtx.StartLba, InitCtx.EndLba, InitCtx.BlockSize);
  }

  /* --- Read headers (read-only) --- */
  ZeroMem (&BootHdr, sizeof (BootHdr));
  ZeroMem (&VendorHdr, sizeof (VendorHdr));
  ZeroMem (&InitHdr, sizeof (InitHdr));

  Status = ZrReadPartitionRange (&BootCtx, 0, sizeof (BootHdr), &BootHdr, L"boot_a hdr");
  if (EFI_ERROR (Status)) { return Status; }
  Status = ZrReadPartitionRange (&VendorCtx, 0, sizeof (VendorHdr), &VendorHdr, L"vendor_boot_a hdr");
  if (EFI_ERROR (Status)) { return Status; }
  Status = ZrReadPartitionRange (&InitCtx, 0, sizeof (InitHdr), &InitHdr, L"init_boot_a hdr");
  if (EFI_ERROR (Status)) { return Status; }

  /* --- Validate headers --- */
  if (CompareMem (BootHdr.Magic, "ANDROID!", 8) != 0 || BootHdr.HeaderVersion != 4) {
    Print (L"[ERR] boot_a bad magic/version\n"); return EFI_UNSUPPORTED;
  }
  if (CompareMem (VendorHdr.Magic, "VNDRBOOT", 8) != 0 || VendorHdr.HeaderVersion != 4) {
    Print (L"[ERR] vendor_boot_a bad magic/version\n"); return EFI_UNSUPPORTED;
  }
  if (CompareMem (InitHdr.Magic, "ANDROID!", 8) != 0 || InitHdr.HeaderVersion != 4) {
    Print (L"[ERR] init_boot_a bad magic/version\n"); return EFI_UNSUPPORTED;
  }
  if (VendorHdr.PageSize != 4096) {
    Print (L"[ERR] unexpected vendor_boot page_size=%u\n", VendorHdr.PageSize);
    return EFI_UNSUPPORTED;
  }

  Print (L"[OK] headers: boot.v4 kernel=%u vendor.v4 page=%u ramdisk=%u dtb=%u init.v4 ramdisk=%u\n",
         BootHdr.KernelSize, VendorHdr.PageSize, VendorHdr.VendorRamdiskSize,
         VendorHdr.DtbSize, InitHdr.RamdiskSize);

  /* --- Compute offsets (GKI v4) --- */
  BootKernelOff = AlignUpU64 (BootHdr.HeaderSize, 4096);
  InitRamdiskOff = AlignUpU64 (InitHdr.HeaderSize, 4096);
  VendorRamdiskOff = (UINT64)VendorHdr.PageSize;
  VendorRamdiskTableOff = VendorRamdiskOff + AlignUpU64 (VendorHdr.VendorRamdiskSize, VendorHdr.PageSize);
  VendorDtbOff = VendorRamdiskTableOff
               + AlignUpU64 ((UINTN)VendorHdr.VendorRamdiskTableSize, VendorHdr.PageSize)
               + AlignUpU64 ((UINTN)VendorHdr.BootconfigSize, VendorHdr.PageSize);

  KernelCompressedSize = BootHdr.KernelSize;
  VendorRamdiskSize = VendorHdr.VendorRamdiskSize;
  InitRamdiskSize = InitHdr.RamdiskSize;
  DtbSize = VendorHdr.DtbSize;

  Print (L"[INFO] offsets: boot.kernel@0x%lx vendor.ramdisk@0x%lx vendor.dtb@0x%lx init.ramdisk@0x%lx\n",
         BootKernelOff, VendorRamdiskOff, VendorDtbOff, InitRamdiskOff);

  /* --- Bounds checks against reserved payload window --- */
  if (KernelCompressedSize == 0 || KernelCompressedSize > ZR_KERNEL_COMP_MAX_SIZE) {
    Print (L"[ERR] kernel compressed size invalid: %u\n", (UINT32)KernelCompressedSize); return EFI_BAD_BUFFER_SIZE;
  }
  if (VendorRamdiskSize == 0 || InitRamdiskSize == 0) {
    Print (L"[ERR] ramdisk size invalid\n"); return EFI_BAD_BUFFER_SIZE;
  }
  if (DtbSize == 0 || DtbSize > ZR_DTB_MAX_SIZE) {
    Print (L"[ERR] dtb size invalid: %u\n", (UINT32)DtbSize); return EFI_BAD_BUFFER_SIZE;
  }
  if ((UINT64)VendorRamdiskSize + InitRamdiskSize > ZR_INITRD_MAX_SIZE) {
    Print (L"[ERR] combined ramdisk too large\n"); return EFI_BAD_BUFFER_SIZE;
  }

  BootconfigAppendSize = ZR_BOOTCONFIG_SIZE + 0 /*pad*/ + 4 + 4 + 12;
  CombinedInitrdSize = (UINTN)VendorRamdiskSize + (UINTN)InitRamdiskSize + BootconfigAppendSize;
  if (CombinedInitrdSize > ZR_INITRD_MAX_SIZE) {
    Print (L"[ERR] combined initrd+bootconfig too large: %u\n", (UINT32)CombinedInitrdSize);
    return EFI_BAD_BUFFER_SIZE;
  }

  /* --- Sanity: vendor ramdisk table entry (informational) --- */
  if (VendorHdr.VendorRamdiskTableEntryNum != 0) {
    VENDOR_RAMDISK_TABLE_ENTRY_V4 Vrt;
    if (VendorHdr.VendorRamdiskTableEntrySize < sizeof (VENDOR_RAMDISK_TABLE_ENTRY_V4)) {
      Print (L"[ERR] vendor_ramdisk_table_entry_size too small\n"); return EFI_UNSUPPORTED;
    }
    Status = ZrReadPartitionRange (&VendorCtx, VendorRamdiskTableOff, sizeof (Vrt), &Vrt, L"vendor ramdisk table[0]");
    if (EFI_ERROR (Status)) { return Status; }
    Print (L"[INFO] vendor_ramdisk_table[0]: type=%u size=%u offset=%u\n", Vrt.RamdiskType, Vrt.RamdiskSize, Vrt.RamdiskOffset);
    if (Vrt.RamdiskType != 1 || Vrt.RamdiskSize != VendorHdr.VendorRamdiskSize || Vrt.RamdiskOffset != 0) {
      Print (L"[WARN] unexpected vendor ramdisk table entry; continuing only if sizes match header\n");
    }
  }

  /* --- Fixed staging pointers (inside reserved Linux Payload window) --- */
  KernelComp = (UINT8 *)(UINTN)ZR_KERNEL_COMP_ADDR;
  KernelDst  = (UINT8 *)(UINTN)ZR_KERNEL_ADDR;
  DtbDst     = (UINT8 *)(UINTN)ZR_DTB_ADDR;
  InitrdDst  = (UINT8 *)(UINTN)ZR_INITRD_ADDR;
  AblDtbSrc  = (UINT8 *)(UINTN)ZR_ABL_DTB_ADDR;

  Print (L"\n[PLAN] staging:\n");
  Print (L"  kernel.lz4  -> 0x%lx (%u bytes)\n", (UINT64)(UINTN)KernelComp, (UINT32)KernelCompressedSize);
  Print (L"  kernel.img  -> 0x%lx (max %u)\n", (UINT64)(UINTN)KernelDst, (UINT32)ZR_KERNEL_MAX_SIZE);
  Print (L"  dtb work    -> 0x%lx (%u bytes src)\n", (UINT64)(UINTN)DtbDst, (UINT32)DtbSize);
  Print (L"  initrd      -> 0x%lx (%u bytes combined)\n", (UINT64)(UINTN)InitrdDst, (UINT32)CombinedInitrdSize);
  Print (L"  abl dtb src  = 0x%lx (reserved, read-only source)\n", (UINT64)(UINTN)AblDtbSrc);

  /* --- Read kernel compressed (READ-ONLY) --- */
  Status = ZrReadPartitionRange (&BootCtx, BootKernelOff, KernelCompressedSize, KernelComp, L"boot_a kernel(lz4)");
  if (EFI_ERROR (Status)) { Print (L"[ERR] kernel read failed: %r\n", Status); return Status; }
  PrintHexPreview (KernelComp, KernelCompressedSize);

  /* --- Read vendor ramdisk (READ-ONLY) --- */
  Status = ZrReadPartitionRange (&VendorCtx, VendorRamdiskOff, VendorRamdiskSize, InitrdDst, L"vendor_boot_a ramdisk");
  if (EFI_ERROR (Status)) { Print (L"[ERR] vendor ramdisk read failed: %r\n", Status); return Status; }
  PrintHexPreview (InitrdDst, VendorRamdiskSize);

  /* --- Read init_boot ramdisk (READ-ONLY) --- */
  Status = ZrReadPartitionRange (&InitCtx, InitRamdiskOff, InitRamdiskSize, InitrdDst + VendorRamdiskSize, L"init_boot_a ramdisk");
  if (EFI_ERROR (Status)) { Print (L"[ERR] init_boot ramdisk read failed: %r\n", Status); return Status; }
  PrintHexPreview (InitrdDst + VendorRamdiskSize, InitRamdiskSize);

  /* --- Append bootconfig trailer (in RAM only) --- */
  {
    UINT8 *p = InitrdDst + VendorRamdiskSize + InitRamdiskSize;
    UINTN bcOff = 0;

    CopyMem (p + bcOff, BootconfigBuf, ZR_BOOTCONFIG_SIZE);
    bcOff += ZR_BOOTCONFIG_SIZE;
    /* padding: 0 bytes because 848%4==0 */
    CopyMem (p + bcOff, &BootconfigSizeField, sizeof (BootconfigSizeField));
    bcOff += 4;
    CopyMem (p + bcOff, &BootconfigChecksum, sizeof (BootconfigChecksum));
    bcOff += 4;
    CopyMem (p + bcOff, mBootconfigMagic, sizeof (mBootconfigMagic));
    bcOff += 12;

    if ((UINTN)VendorRamdiskSize + (UINTN)InitRamdiskSize + bcOff != CombinedInitrdSize) {
      Print (L"[ERR] internal initrd size mismatch\n");
      return EFI_BAD_BUFFER_SIZE;
    }
    Print (L"[OK] bootconfig appended: raw=%u bytes trailer=20 total=%u\n",
           (UINT32)ZR_BOOTCONFIG_SIZE, (UINT32)CombinedInitrdSize);
    Print (L"     bootconfig size_field=%u checksum=0x%08x\n", BootconfigSizeField, BootconfigChecksum);
    FreePool (BootconfigBuf);
    BootconfigBuf = NULL;
  }

  /* --- DTB: copy live ABL DTB from reserved handoff addr (no partition read) --- */
  /* This preserves ABL/stock chosen props (atag,videolfb,ram_console,mrdump,...)
   * and reserved-memory/mblock layout that vendor_boot DTB lacks.
   * We validate magic/size before use and abort on mismatch. */
  {
    UINT32 AblMagic;
    UINT32 AblTotal;

    CopyMem (&AblMagic, AblDtbSrc, sizeof (AblMagic));
    if (Fdt32ToCpu (AblMagic) != 0xd00dfeedU) {
      Print (L"[ERR] ABL DTB magic invalid at 0x%lx (got 0x%08x)\n",
             (UINT64)(UINTN)AblDtbSrc, Fdt32ToCpu (AblMagic));
      Print (L"      Aborting: cannot safely reuse live DTB handoff.\n");
      return EFI_NOT_FOUND;
    }
    AblTotal = Fdt32ToCpu (*(CONST UINT32 *)(AblDtbSrc + 4));
    if (AblTotal < 0x1000 || AblTotal > ZR_ABL_DTB_RESERVED_SIZE || AblTotal > ZR_DTB_MAX_SIZE) {
      Print (L"[ERR] ABL DTB size invalid: %u\n", AblTotal);
      return EFI_BAD_BUFFER_SIZE;
    }

    Print (L"[OK] ABL DTB found at 0x%lx (total=%u bytes)\n", (UINT64)(UINTN)AblDtbSrc, AblTotal);
    ZeroMem (DtbDst, ZR_DTB_MAX_SIZE);
    /* Expand into working buffer so we can edit props safely. */
    DtbErr = FdtOpenInto (AblDtbSrc, DtbDst, (INT32)ZR_DTB_MAX_SIZE);
    if (DtbErr != 0) {
      Print (L"[ERR] FdtOpenInto failed: %d\n", DtbErr);
      return EFI_DEVICE_ERROR;
    }
  }

  /* --- Patch DTB chosen initrd pointers (minimal, exact change) --- */
  DtbNode = FdtPathOffset (DtbDst, "/chosen");
  if (DtbNode < 0) {
    Print (L"[ERR] /chosen not found in DTB: %d\n", DtbNode);
    return EFI_NOT_FOUND;
  }

  {
    UINT32 InitrdStartBe = CpuToFdt32 ((UINT32)ZR_INITRD_ADDR);
    UINT32 InitrdEndBe;

    NewInitrdEnd = ZR_INITRD_ADDR + (UINT64)CombinedInitrdSize;
    if (NewInitrdEnd > 0xFFFFFFFFULL) {
      Print (L"[ERR] initrd end exceeds 32-bit\n");
      return EFI_BAD_BUFFER_SIZE;
    }
    InitrdEndBe = CpuToFdt32 ((UINT32)NewInitrdEnd);

    Print (L"\n[DTB PATCH] /chosen only (no other props touched):\n");
    Print (L"  linux,initrd-start: (ABL/live) -> 0x%08x\n", (UINT32)ZR_INITRD_ADDR);
    Print (L"  linux,initrd-end:   (ABL/live) -> 0x%08x\n", (UINT32)NewInitrdEnd);

    DtbErr = FdtSetProp (DtbDst, DtbNode, "linux,initrd-start", &InitrdStartBe, sizeof (InitrdStartBe));
    if (DtbErr != 0) { Print (L"[ERR] set initrd-start failed: %d\n", DtbErr); return EFI_DEVICE_ERROR; }
    DtbErr = FdtSetProp (DtbDst, DtbNode, "linux,initrd-end", &InitrdEndBe, sizeof (InitrdEndBe));
    if (DtbErr != 0) { Print (L"[ERR] set initrd-end failed: %d\n", DtbErr); return EFI_DEVICE_ERROR; }

    DtbErr = FdtPack (DtbDst);
    if (DtbErr != 0) { Print (L"[ERR] FdtPack failed: %d\n", DtbErr); return EFI_DEVICE_ERROR; }
  }

  /* --- Verify DTB readback --- */
  Prop = (CONST FDT_PROPERTY *)FdtGetProperty (DtbDst, DtbNode, "linux,initrd-start", &PropLen);
  if (Prop == NULL || PropLen != 4) {
    Print (L"[ERR] initrd-start readback failed\n"); return EFI_DEVICE_ERROR;
  }
  {
    UINT32 Tmp32;
    CopyMem (&Tmp32, Prop->Data, sizeof (Tmp32));
    ReadBackStart = Fdt32ToCpu (Tmp32);
  }

  Prop = (CONST FDT_PROPERTY *)FdtGetProperty (DtbDst, DtbNode, "linux,initrd-end", &PropLen);
  if (Prop == NULL || PropLen != 4) {
    Print (L"[ERR] initrd-end readback failed\n"); return EFI_DEVICE_ERROR;
  }
  {
    UINT32 Tmp32;
    CopyMem (&Tmp32, Prop->Data, sizeof (Tmp32));
    ReadBackEnd = Fdt32ToCpu (Tmp32);
  }

  if (ReadBackStart != ZR_INITRD_ADDR || ReadBackEnd != NewInitrdEnd) {
    Print (L"[ERR] DTB readback mismatch start=0x%lx end=0x%lx\n", ReadBackStart, ReadBackEnd);
    return EFI_COMPROMISED_DATA;
  }
  Print (L"[OK] DTB readback: initrd 0x%lx..0x%lx (%lu bytes)\n",
         ReadBackStart, ReadBackEnd, (UINT64)(ReadBackEnd - ReadBackStart));

  /* --- Decompress kernel (LZ4 legacy) --- */
  Print (L"\n[LOAD] decompressing kernel LZ4 legacy...\n");
  Status = Lz4DecompressLegacyFrame (
             KernelComp, KernelCompressedSize,
             KernelDst, (UINTN)ZR_KERNEL_MAX_SIZE,
             &DecompressedKernelSize);
  if (EFI_ERROR (Status)) {
    Print (L"[ERR] LZ4 decompression failed: %r\n", Status);
    return Status;
  }
  Print (L"[OK] kernel decompressed: %u bytes (0x%lx)\n",
         (UINT32)DecompressedKernelSize, (UINT64)DecompressedKernelSize);

  /* --- Verify kernel image --- */
  if (DecompressedKernelSize < 0x40) {
    Print (L"[ERR] kernel too small\n"); return EFI_COMPROMISED_DATA;
  }
  {
    UINT32 KMagic = *(UINT32 *)(KernelDst + 56);
    UINT64 ImageSize = *(UINT64 *)(KernelDst + 16);
    UINT64 TextOffset = *(UINT64 *)(KernelDst + 8);
    if (KMagic != ZR_ARM64_IMAGE_MAGIC) {
      Print (L"[ERR] kernel ARM64 magic mismatch: 0x%08x\n", KMagic);
      return EFI_COMPROMISED_DATA;
    }
    if (TextOffset != 0) {
      Print (L"[WARN] kernel text_offset=0x%lx (expected 0); using image base as entry\n", TextOffset);
    }
    if (ImageSize < DecompressedKernelSize || ImageSize > ZR_KERNEL_MAX_SIZE) {
      Print (L"[ERR] kernel image_size invalid: 0x%lx (decompressed 0x%lx)\n",
             ImageSize, (UINT64)DecompressedKernelSize);
      return EFI_COMPROMISED_DATA;
    }
    Print (L"[OK] ARM64 Image magic=ARM64 text_offset=0x%lx image_size=0x%lx\n", TextOffset, ImageSize);
  }

  /* --- Verify initrd bounds/layout --- */
  if (ReadBackEnd != ReadBackStart + CombinedInitrdSize) {
    Print (L"[ERR] initrd end != start+size\n");
    return EFI_COMPROMISED_DATA;
  }
  {
    /* Sanity: bootconfig magic at expected tail position */
    UINT8 *Tail = InitrdDst + CombinedInitrdSize - 12;
    if (CompareMem (Tail, mBootconfigMagic, 12) != 0) {
      Print (L"[ERR] bootconfig trailer magic missing\n");
      return EFI_COMPROMISED_DATA;
    }
  }

  /* --- Final verification summary --- */
  Print (L"\n=== VERIFICATION PASSED (in-memory, no writes) ===\n");
  Print (L"slot             : %c (user-selected)\n", Slot);
  Print (L"kernel src       : boot_a LBA range read only\n");
  Print (L"vendor/initrd src: vendor_boot_a + init_boot_a read only\n");
  Print (L"dtb src          : live ABL DTB @0x%lx (validated, copied)\n", (UINT64)ZR_ABL_DTB_ADDR);
  Print (L"kernel entry     : 0x%lx (decompressed ARM64 Image)\n", (UINT64)ZR_KERNEL_ADDR);
  Print (L"dtb              : 0x%lx (fdt totalsize=%u)\n", (UINT64)ZR_DTB_ADDR, FdtTotalSize (DtbDst));
  Print (L"initrd           : 0x%lx..0x%lx (%u bytes)\n",
         (UINT64)ZR_INITRD_ADDR, (UINT64)NewInitrdEnd, (UINT32)CombinedInitrdSize);
  Print (L"bootconfig       : embedded slot _a, size=%u sum=0x%08x\n",
         (UINT32)ZR_BOOTCONFIG_SIZE, BootconfigChecksum);
  Print (L"DTB patch        : /chosen linux,initrd-start/end only\n");
  Print (L"NOT DONE         : no ExitBootServices, no jump, no storage write\n");

  Status = WaitConfirmOrAbort (&Confirmed);
  if (EFI_ERROR (Status) || !Confirmed) {
    Print (L"\n[ABORT] User aborted. Returning to menu. No side effects.\n");
    return EFI_ABORTED;
  }

  Print (L"\n[BOOT] Final confirmation received. Preparing ExitBootServices...\n");
  Print (L"[BOOT] After EBS: mask already handled by HandoffQuiesceDxe; disabling caches/MMU and jumping.\n");

  /* --- ExitBootServices (point of no return) --- */
  Map = NULL;
  MapSize = 0;
  DescSize = 0;
  DescVer = 0;
  MapKey = 0;

  Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVer);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    Print (L"[ERR] GetMemoryMap probe failed: %r\n", Status);
    return Status;
  }
  MapSize += 2 * DescSize;
  Map = AllocatePool (MapSize);
  if (Map == NULL) {
    Print (L"[ERR] memory map alloc failed\n");
    return EFI_OUT_OF_RESOURCES;
  }
  Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVer);
  if (EFI_ERROR (Status)) {
    Print (L"[ERR] GetMemoryMap failed: %r\n", Status);
    FreePool (Map);
    return Status;
  }

  Status = gBS->ExitBootServices (ImageHandle, MapKey);
  if (EFI_ERROR (Status)) {
    /* Retry once with fresh map */
    MapSize = 0;
    FreePool (Map);
    Map = NULL;
    Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVer);
    if (Status == EFI_BUFFER_TOO_SMALL) {
      MapSize += 2 * DescSize;
      Map = AllocatePool (MapSize);
      if (Map != NULL) {
        Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, &DescVer);
        if (!EFI_ERROR (Status)) {
          Status = gBS->ExitBootServices (ImageHandle, MapKey);
        }
      }
    }
  }
  if (EFI_ERROR (Status)) {
    /* Can't safely print after partial EBS attempts; just hang visibly later if jump impossible. */
    goto Hang;
  }

  /* No UEFI services after this point. */
  ArmDisableInterrupts ();

  /* Ensure payload is visible to CPU after MMU off. */
  WriteBackDataCacheRange (KernelDst, DecompressedKernelSize);
  WriteBackDataCacheRange (DtbDst, FdtTotalSize (DtbDst));
  WriteBackDataCacheRange (InitrdDst, CombinedInitrdSize);
  InvalidateInstructionCacheRange (KernelDst, DecompressedKernelSize);

  ArmDisableCachesAndMmu ();
  JumpToKernelAArch64 ((UINTN)ZR_KERNEL_ADDR, (UINTN)ZR_DTB_ADDR);

Hang:
  for (;;) {
    __asm__ volatile ("wfi");
  }

  /* unreachable */
  return EFI_DEVICE_ERROR;
}
