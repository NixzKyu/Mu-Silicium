
/** @file
  Read-only Android GKI v4 boot info / staging loader (zircon).

  SAFETY: READ-ONLY.
  - Uses ONLY BlockIo->ReadBlocks / DiskIo->ReadDisk and AllocatePages.
  - NEVER calls WriteBlocks, EraseBlocks, WriteBlocksEx, DiskIo->WriteDisk,
    or any filesystem/partition write API.
  - Does NOT call ExitBootServices. Does NOT jump to kernel.
**/

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>

#pragma pack(1)
typedef struct {
  UINT8   Magic[8];
  UINT32  KernelSize;
  UINT32  RamdiskSize;
  UINT32  OsVersion;
  UINT32  HeaderSize;
  UINT32  Reserved[4];
  UINT32  HeaderVersion;
  UINT8   Cmdline[1536];
} ANDROID_BOOT_HEADER_V4;

typedef struct {
  UINT8   Magic[8];
  UINT32  HeaderVersion;
  UINT32  PageSize;
  UINT32  KernelAddr;
  UINT32  RamdiskAddr;
  UINT32  VendorRamdiskSize;
  UINT8   Cmdline[2048];
  UINT32  TagsAddr;
  UINT8   Name[16];
  UINT32  HeaderSize;
  UINT32  DtbSize;
  UINT64  DtbAddr;
  UINT32  VendorRamdiskTableSize;
  UINT32  VendorRamdiskTableEntryNum;
  UINT32  VendorRamdiskTableEntrySize;
  UINT32  BootconfigSize;
} VENDOR_BOOT_HEADER_V4;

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
  EFI_HANDLE             Handle;
  EFI_BLOCK_IO_PROTOCOL  *BlockIo;
  EFI_DISK_IO_PROTOCOL   *DiskIo;
} DISK_CTX;

STATIC UINT32 Crc32Simple(CONST VOID *Data, UINTN Size) {
  CONST UINT8 *Buf = (CONST UINT8*)Data;
  UINT32 Crc = 0xFFFFFFFFu;
  UINTN i,j;
  for (i=0;i<Size;i++) { Crc ^= Buf[i]; for(j=0;j<8;j++){ UINT32 m=-(Crc&1u); Crc=(Crc>>1)^(0xEDB88320u&m);} }
  return ~Crc;
}

STATIC VOID PrintSampleBytes(CONST VOID *Data, UINTN Size) {
  CONST UINT8 *B = (CONST UINT8*)Data;
  UINTN n = Size < 16 ? Size : 16;
  UINTN i;
  Print(L"  sample[0..%u): ", (UINT32)n);
  for (i=0;i<n;i++) Print(L"%02x ", B[i]);
  Print(L"\n");
}

STATIC BOOLEAN NameEq16(CONST CHAR16 *A, CONST CHAR16 *B) {
  while (*A && *B) { if (*A != *B) return FALSE; A++; B++; }
  return (*A == 0 && *B == 0);
}

STATIC EFI_STATUS ReadDiskRO(DISK_CTX *Ctx, UINT64 Offset, UINTN Size, VOID *Buffer) {
  // READ ONLY path. No WriteBlocks/EraseBlocks/WriteBlocksEx/WriteDisk.
  if (Ctx->DiskIo != NULL) {
    return Ctx->DiskIo->ReadDisk(Ctx->DiskIo, Ctx->BlockIo->Media->MediaId, Offset, Size, Buffer);
  }
  {
    UINT32 BlockSize = Ctx->BlockIo->Media->BlockSize;
    UINT64 Lba = Offset / BlockSize;
    UINTN  Off = (UINTN)(Offset % BlockSize);
    UINTN  Total = Off + Size;
    UINTN  Blocks = (Total + BlockSize - 1) / BlockSize;
    UINTN  BufSize = Blocks * BlockSize;
    UINT8  *Tmp;
    EFI_STATUS Status;
    Tmp = AllocatePages(EFI_SIZE_TO_PAGES(BufSize));
    if (Tmp == NULL) return EFI_OUT_OF_RESOURCES;
    Status = Ctx->BlockIo->ReadBlocks(Ctx->BlockIo, Ctx->BlockIo->Media->MediaId, Lba, BufSize, Tmp);
    if (!EFI_ERROR(Status)) { CopyMem(Buffer, Tmp + Off, Size); }
    FreePages(Tmp, EFI_SIZE_TO_PAGES(BufSize));
    return Status;
  }
}

STATIC EFI_STATUS FindPartitionByName(CHAR16 *TargetName, DISK_CTX *OutCtx, UINT64 *StartLba, UINT64 *EndLba, UINT32 *BlockSize) {
  EFI_STATUS Status;
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0, i;
  SetMem(OutCtx, sizeof(*OutCtx), 0);
  Status = gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR(Status)) return Status;
  for (i=0;i<Count;i++) {
    EFI_BLOCK_IO_PROTOCOL *BlockIo=NULL; EFI_DISK_IO_PROTOCOL *DiskIo=NULL;
    UINT8 Hdr[512]; UINT64 PartEntryLba; UINT32 NumEntries, EntrySize; UINT8 *Entries; UINTN e; DISK_CTX Ctx;
    Status = gBS->HandleProtocol(Handles[i], &gEfiBlockIoProtocolGuid, (VOID**)&BlockIo);
    if (EFI_ERROR(Status) || BlockIo == NULL || !BlockIo->Media->MediaPresent) continue;
    if (BlockIo->Media->BlockSize < 512) continue;
    gBS->HandleProtocol(Handles[i], &gEfiDiskIoProtocolGuid, (VOID**)&DiskIo);
    Ctx.Handle=Handles[i]; Ctx.BlockIo=BlockIo; Ctx.DiskIo=DiskIo;
    Status = ReadDiskRO(&Ctx, BlockIo->Media->BlockSize /* LBA1 */, 512, Hdr);
    if (EFI_ERROR(Status)) continue;
    if (CompareMem(Hdr, "EFI PART", 8) != 0) continue;
    CopyMem(&PartEntryLba, Hdr+72, sizeof(UINT64));
    CopyMem(&NumEntries,   Hdr+80, sizeof(UINT32));
    CopyMem(&EntrySize,    Hdr+84, sizeof(UINT32));
    if (EntrySize < sizeof(GPT_ENTRY) || EntrySize > 1024 || NumEntries == 0 || NumEntries > 512) continue;
    Entries = AllocateZeroPool((UINTN)NumEntries * EntrySize);
    if (Entries == NULL) continue;
    Status = ReadDiskRO(&Ctx, PartEntryLba * BlockIo->Media->BlockSize, (UINTN)NumEntries * EntrySize, Entries);
    if (EFI_ERROR(Status)) { FreePool(Entries); continue; }
    for (e=0;e<NumEntries;e++) {
      GPT_ENTRY *Ent = (GPT_ENTRY*)(Entries + e*EntrySize);
      BOOLEAN AllZero=TRUE; UINTN b;
      for (b=0;b<16;b++) { if (Ent->TypeGuid[b]!=0){AllZero=FALSE; break;} }
      if (AllZero) continue;
      if (NameEq16(Ent->Name, TargetName)) {
        *OutCtx=* (DISK_CTX*)&Ctx; *StartLba=Ent->FirstLba; *EndLba=Ent->LastLba; *BlockSize=BlockIo->Media->BlockSize;
        Print(L"[FOUND] %s handle=%p LBA=%lu..%lu block=%u\n", TargetName, Handles[i], Ent->FirstLba, Ent->LastLba, BlockIo->Media->BlockSize);
        FreePool(Entries); FreePool(Handles); return EFI_SUCCESS;
      }
    }
    FreePool(Entries);
  }
  if (Handles) FreePool(Handles);
  return EFI_NOT_FOUND;
}

STATIC EFI_STATUS StageBlobReadOnly(DISK_CTX *Ctx, UINT64 PartStartLba, UINT32 BlockSize, UINT64 OffsetInPart, UINTN Size, EFI_PHYSICAL_ADDRESS PreferredAddr, CONST CHAR16 *Name, EFI_PHYSICAL_ADDRESS *OutAddr) {
  EFI_STATUS Status;
  EFI_PHYSICAL_ADDRESS Addr = PreferredAddr;
  UINTN Pages = EFI_SIZE_TO_PAGES(Size);
  UINT64 SrcOffset = PartStartLba * (UINT64)BlockSize + OffsetInPart;
  UINT64 SrcEnd = SrcOffset + Size;
  UINT64 SrcLbaStart = SrcOffset / BlockSize;
  UINT64 SrcLbaEnd = (SrcEnd + BlockSize - 1) / BlockSize;

  Print(L"\n[%s] source LBA range: %lu..%lu (offset 0x%lx bytes, size %lu bytes)\n", Name, SrcLbaStart, SrcLbaEnd, SrcOffset, (UINT64)Size);
  Print(L"[%s] requested staging addr: 0x%lx pages=%u\n", Name, PreferredAddr, (UINT32)Pages);

  // Ask allocator for preferred address; do NOT assume it's free.
  Status = gBS->AllocatePages(AllocateAddress, EfiBootServicesData, Pages, &Addr);
  if (EFI_ERROR(Status)) {
    Print(L"[%s] AllocatePages(AllocateAddress,0x%lx) FAILED: %r (DXE may own it)\n", Name, PreferredAddr, Status);
    Print(L"[%s] trying AllocateAnyPages instead (staging only, no jump)\n", Name);
    Status = gBS->AllocatePages(AllocateAnyPages, EfiBootServicesData, Pages, &Addr);
    if (EFI_ERROR(Status)) {
      Print(L"[%s] AllocateAnyPages FAILED: %r\n", Name, Status);
      return Status;
    }
    Print(L"[%s] allocated at fallback addr: 0x%lx\n", Name, Addr);
  } else {
    Print(L"[%s] allocator confirmed preferred addr: 0x%lx\n", Name, Addr);
  }

  SetMem((VOID*)(UINTN)Addr, Size, 0);
  Status = ReadDiskRO(Ctx, SrcOffset, Size, (VOID*)(UINTN)Addr);
  if (EFI_ERROR(Status)) {
    Print(L"[%s] READ FAILED: %r (no write performed)\n", Name, Status);
    gBS->FreePages(Addr, Pages);
    return Status;
  }

  Print(L"[%s] read OK -> dest=0x%lx size=%lu crc32=0x%08x\n", Name, Addr, (UINT64)Size, Crc32Simple((VOID*)(UINTN)Addr, Size));
  PrintSampleBytes((VOID*)(UINTN)Addr, Size);
  *OutAddr = Addr;
  return EFI_SUCCESS;
}

STATIC VOID PrintSlotDecision(CHAR16 *SlotSuffix) {
  // No real slot metadata parser implemented. Default is _a and we say why.
  Print(L"[SLOT] defaulting to slot '%s'\n", SlotSuffix);
  Print(L"[SLOT] reason: no Android slot metadata parser implemented in this read-only tool; device was observed active _a earlier. NOT silently guessed beyond this explicit default.\n");
}

EFIAPI
EFI_STATUS
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS Status;
  CHAR16 SlotSuffix[4] = L"_a";
  CHAR16 BootName[32];
  CHAR16 VendorName[32];
  CHAR16 InitName[32];
  DISK_CTX BootCtx, VendorCtx, InitCtx;
  UINT64 BootStart=0,BootEnd=0,VendorStart=0,VendorEnd=0,InitStart=0,InitEnd=0;
  UINT32 BootBs=0,VendorBs=0,InitBs=0;
  VOID *BootHdrBuf=NULL,*VendorHdrBuf=NULL,*InitHdrBuf=NULL;
  ANDROID_BOOT_HEADER_V4 *BootHdr;
  VENDOR_BOOT_HEADER_V4 *VendorHdr;
  ANDROID_BOOT_HEADER_V4 *InitHdr;
  EFI_PHYSICAL_ADDRESS KernelStaging=0, InitRdStaging=0, VendorRdStaging=0, DtbStaging=0;
  UINTN VendorHdrReadSize;

  Print(L"\n=== zircon AndroidBootInfo (READ-ONLY, NO JUMP) ===\n");
  Print(L"Safety: uses ReadBlocks/ReadDisk + AllocatePages only. No WriteBlocks/EraseBlocks/WriteBlocksEx. No ExitBootServices. No kernel jump.\n\n");

  PrintSlotDecision(SlotSuffix);
  UnicodeSPrint(BootName, sizeof(BootName), L"boot%s", SlotSuffix);
  UnicodeSPrint(VendorName, sizeof(VendorName), L"vendor_boot%s", SlotSuffix);
  UnicodeSPrint(InitName, sizeof(InitName), L"init_boot%s", SlotSuffix);

  Status = FindPartitionByName(BootName, &BootCtx, &BootStart, &BootEnd, &BootBs);
  if (EFI_ERROR(Status)) { Print(L"[ERR] %s not found: %r\n", BootName, Status); return Status; }
  Status = FindPartitionByName(VendorName, &VendorCtx, &VendorStart, &VendorEnd, &VendorBs);
  if (EFI_ERROR(Status)) { Print(L"[ERR] %s not found: %r\n", VendorName, Status); return Status; }
  Status = FindPartitionByName(InitName, &InitCtx, &InitStart, &InitEnd, &InitBs);
  if (EFI_ERROR(Status)) { Print(L"[ERR] %s not found: %r\n", InitName, Status); return Status; }

  BootHdrBuf = AllocateZeroPool(4096);
  VendorHdrBuf = AllocateZeroPool(4096);
  InitHdrBuf = AllocateZeroPool(4096);
  if (!BootHdrBuf || !VendorHdrBuf || !InitHdrBuf) { Print(L"[ERR] header alloc failed\n"); return EFI_OUT_OF_RESOURCES; }

  Status = ReadDiskRO(&BootCtx, BootStart * BootBs, 4096, BootHdrBuf);
  if (EFI_ERROR(Status)) { Print(L"[ERR] read boot header: %r\n", Status); return Status; }
  Status = ReadDiskRO(&VendorCtx, VendorStart * VendorBs, 4096, VendorHdrBuf);
  if (EFI_ERROR(Status)) { Print(L"[ERR] read vendor_boot header: %r\n", Status); return Status; }
  Status = ReadDiskRO(&InitCtx, InitStart * InitBs, 4096, InitHdrBuf);
  if (EFI_ERROR(Status)) { Print(L"[ERR] read init_boot header: %r\n", Status); return Status; }

  BootHdr = (ANDROID_BOOT_HEADER_V4*)BootHdrBuf;
  VendorHdr = (VENDOR_BOOT_HEADER_V4*)VendorHdrBuf;
  InitHdr = (ANDROID_BOOT_HEADER_V4*)InitHdrBuf;

  Print(L"\n--- boot header ---\n");
  Print(L"magic: %c%c%c%c%c%c%c%c\n", BootHdr->Magic[0],BootHdr->Magic[1],BootHdr->Magic[2],BootHdr->Magic[3],BootHdr->Magic[4],BootHdr->Magic[5],BootHdr->Magic[6],BootHdr->Magic[7]);
  Print(L"header_version=%u header_size=%u kernel_size=%u ramdisk_size=%u\n", BootHdr->HeaderVersion, BootHdr->HeaderSize, BootHdr->KernelSize, BootHdr->RamdiskSize);

  Print(L"\n--- vendor_boot header ---\n");
  Print(L"magic: %c%c%c%c%c%c%c%c\n", VendorHdr->Magic[0],VendorHdr->Magic[1],VendorHdr->Magic[2],VendorHdr->Magic[3],VendorHdr->Magic[4],VendorHdr->Magic[5],VendorHdr->Magic[6],VendorHdr->Magic[7]);
  Print(L"header_version=%u page_size=%u header_size=%u\n", VendorHdr->HeaderVersion, VendorHdr->PageSize, VendorHdr->HeaderSize);
  Print(L"kernel_addr=0x%x ramdisk_addr=0x%x tags_addr=0x%x dtb_addr=0x%lx\n", VendorHdr->KernelAddr, VendorHdr->RamdiskAddr, VendorHdr->TagsAddr, VendorHdr->DtbAddr);
  Print(L"vendor_ramdisk_size=%u dtb_size=%u bootconfig_size=%u\n", VendorHdr->VendorRamdiskSize, VendorHdr->DtbSize, VendorHdr->BootconfigSize);

  Print(L"\n--- init_boot header ---\n");
  Print(L"magic: %c%c%c%c%c%c%c%c\n", InitHdr->Magic[0],InitHdr->Magic[1],InitHdr->Magic[2],InitHdr->Magic[3],InitHdr->Magic[4],InitHdr->Magic[5],InitHdr->Magic[6],InitHdr->Magic[7]);
  Print(L"header_version=%u header_size=%u kernel_size=%u ramdisk_size=%u\n", InitHdr->HeaderVersion, InitHdr->HeaderSize, InitHdr->KernelSize, InitHdr->RamdiskSize);

  if (CompareMem(BootHdr->Magic, "ANDROID!", 8) != 0 || BootHdr->HeaderVersion != 4) { Print(L"[ERR] boot is not ANDROID v4\n"); return EFI_UNSUPPORTED; }
  if (CompareMem(VendorHdr->Magic, "VNDRBOOT", 8) != 0 || VendorHdr->HeaderVersion < 3) { Print(L"[ERR] vendor_boot is not VNDRBOOT v3/v4\n"); return EFI_UNSUPPORTED; }
  if (CompareMem(InitHdr->Magic, "ANDROID!", 8) != 0 || InitHdr->HeaderVersion != 4) { Print(L"[ERR] init_boot is not ANDROID v4\n"); return EFI_UNSUPPORTED; }

  Print(L"\n--- collision note (NO final jump performed) ---\n");
  Print(L"vendor_boot wants kernel_addr=0x%x (collides with UEFI low RAM/FD), tags/dtb_addr=0x%lx (reserved-hole risk per MemoryMapLib comment).\n", VendorHdr->KernelAddr, VendorHdr->DtbAddr);
  Print(L"This step only stages copies into safe RAM gap. No relocation-to-final and no jump.\n");

  // Step 2 staging: read-only loads into safe staging area.
  VendorHdrReadSize = VendorHdr->PageSize;
  if (VendorHdrReadSize < sizeof(VENDOR_BOOT_HEADER_V4)) VendorHdrReadSize = 4096;

  // Kernel from boot.img: after header, aligned to page_size (v4 uses 4096)
  {
    UINT32 BootPageSize = 4096; // GKI v4 default
    UINT64 KernelOffset = ALIGN_VALUE((UINT64)BootHdr->HeaderSize, BootPageSize);
    Status = StageBlobReadOnly(&BootCtx, BootStart, BootBs, KernelOffset, BootHdr->KernelSize, 0x60000000ULL, L"kernel(boot.img)", &KernelStaging);
    if (EFI_ERROR(Status)) return Status;
  }

  // init_boot ramdisk
  {
    UINT32 PageSize = 4096;
    UINT64 RamdiskOffset = ALIGN_VALUE((UINT64)InitHdr->HeaderSize, PageSize);
    Status = StageBlobReadOnly(&InitCtx, InitStart, InitBs, RamdiskOffset, InitHdr->RamdiskSize, 0x62000000ULL, L"ramdisk(init_boot)", &InitRdStaging);
    if (EFI_ERROR(Status)) return Status;
  }

  // vendor ramdisk (v3/v4: header occupies page 0, vendor ramdisk starts at page_size)
  {
    UINT64 VendorRamdiskOffset = (UINT64)VendorHdr->PageSize;
    Status = StageBlobReadOnly(&VendorCtx, VendorStart, VendorBs, VendorRamdiskOffset, VendorHdr->VendorRamdiskSize, 0x62800000ULL, L"vendor_ramdisk(vendor_boot)", &VendorRdStaging);
    if (EFI_ERROR(Status)) return Status;
  }

  // DTB from vendor_boot
  {
    UINT64 DtbOffset = (UINT64)VendorHdr->PageSize;
    DtbOffset += ALIGN_VALUE((UINT64)VendorHdr->VendorRamdiskSize, VendorHdr->PageSize);
    DtbOffset += ALIGN_VALUE((UINT64)VendorHdr->VendorRamdiskTableSize, VendorHdr->PageSize);
    // vendor boot v4 layout: header page(s), vendor ramdisk, vendor ramdisk table, vendor bootconfig, dtb
    // dtb follows bootconfig in v4
    DtbOffset = (UINT64)VendorHdr->PageSize
              + ALIGN_VALUE((UINT64)VendorHdr->VendorRamdiskSize, VendorHdr->PageSize)
              + ALIGN_VALUE((UINT64)VendorHdr->VendorRamdiskTableSize, VendorHdr->PageSize)
              + ALIGN_VALUE((UINT64)VendorHdr->BootconfigSize, VendorHdr->PageSize);
    Status = StageBlobReadOnly(&VendorCtx, VendorStart, VendorBs, DtbOffset, VendorHdr->DtbSize, 0x68800000ULL, L"dtb(vendor_boot)", &DtbStaging);
    if (EFI_ERROR(Status)) return Status;
  }

  Print(L"\n=== SUMMARY (staged only, no jump) ===\n");
  Print(L"slot=%s (explicit default; not silently guessed)\n", SlotSuffix);
  Print(L"kernel:  size=%u staging=0x%lx intended_final=0x%x\n", BootHdr->KernelSize, KernelStaging, VendorHdr->KernelAddr);
  Print(L"initrd:  size=%u staging=0x%lx (init_boot ramdisk; vendor_ramdisk separate)\n", InitHdr->RamdiskSize, InitRdStaging);
  Print(L"vendrd:  size=%u staging=0x%lx intended_final=0x%x\n", VendorHdr->VendorRamdiskSize, VendorRdStaging, VendorHdr->RamdiskAddr);
  Print(L"dtb:     size=%u staging=0x%lx intended_final=0x%lx\n", VendorHdr->DtbSize, DtbStaging, VendorHdr->DtbAddr);
  Print(L"NO ExitBootServices. NO kernel jump. NO WriteBlocks/EraseBlocks/WriteBlocksEx called.\n");
  Print(L"Done.\n");
  return EFI_SUCCESS;
}
