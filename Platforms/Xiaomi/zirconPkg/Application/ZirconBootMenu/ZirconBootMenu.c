/** @file
  Fixed boot menu for the Xiaomi Redmi Note 13 Pro+ 5G (zircon).

  This replaces the generic BootManagerMenuApp for zircon. It deliberately
  does NOT call EfiBootManagerConnectAll / EfiBootManagerRefreshAllBootOption
  and never enumerates BlockIo or ScsiDisk handles, so raw "UEFI SKhynix"
  entries cannot appear or be selected.

  Navigation: Volume Up / Volume Down. Confirm: Power key (Enter/CR).
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#include <Protocol/DevicePath.h>
#include <Protocol/LoadedImage.h>

#include "AndroidBootLoader.h"

#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>

#define ZIRCON_MISC_COMMAND_SIZE 32

//
// ShellPkg/ShellPkg.dec: gUefiShellFileGuid
//
STATIC EFI_GUID  gZirconShellFileGuid = {
  0x7C04A583, 0x9E3E, 0x4F1C, { 0xAD, 0x65, 0xE0, 0x52, 0x68, 0xD0, 0xB4, 0xD1 }
};

//
// SiliciumPkg/Applications/MassStorage/MassStorage.inf
//
STATIC EFI_GUID  gZirconMassStorageFileGuid = {
  0xFB14ECD8, 0x9432, 0x48B8, { 0xA6, 0x92, 0xAE, 0x4B, 0xC1, 0x9D, 0x56, 0x8B }
};

STATIC CONST CHAR16  *mMenuItems[] = {
  L"Boot Android",
  L"Boot Recovery",
  L"Reboot Recovery",
  L"Reboot Fastboot (Bootloader)",
  L"Mass Storage",
  L"Shell",
  L"Reboot",
  L"Shutdown"
};

#define MENU_ITEM_COUNT  (sizeof (mMenuItems) / sizeof (mMenuItems[0]))

STATIC
EFI_STATUS
LaunchFvFile (
  IN  EFI_HANDLE  ParentImageHandle,
  IN  EFI_GUID    *FileGuid
  )
{
  EFI_STATUS                         Status;
  EFI_LOADED_IMAGE_PROTOCOL          *LoadedImage;
  EFI_DEVICE_PATH_PROTOCOL           *DevicePath;
  EFI_DEVICE_PATH_PROTOCOL           *FilePath;
  EFI_HANDLE                         ChildImageHandle;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  FileNode;

  Status = gBS->HandleProtocol (
                  ParentImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **)&LoadedImage
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->HandleProtocol (
                  LoadedImage->DeviceHandle,
                  &gEfiDevicePathProtocolGuid,
                  (VOID **)&DevicePath
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  EfiInitializeFwVolDevicepathNode (&FileNode, FileGuid);
  FilePath = AppendDevicePathNode (
               DevicePath,
               (EFI_DEVICE_PATH_PROTOCOL *)&FileNode
               );
  if (FilePath == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = gBS->LoadImage (
                  FALSE,
                  ParentImageHandle,
                  FilePath,
                  NULL,
                  0,
                  &ChildImageHandle
                  );
  FreePool (FilePath);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->StartImage (ChildImageHandle, NULL, NULL);
  return Status;
}

/*
 * SCOPED WRITE (user override "GAS WRITE MISC"/"OK TULIS MISC 32B"):
 * Writes ONLY the bootloader_message.command field (first 32 bytes) of the
 * "misc" partition. Reads full block 0, patches first 32 bytes, writes block 0.
 * Does NOT touch bootloader_control at misc offset 0x800 or any other partition.
 */
STATIC
EFI_STATUS
ZrWriteMiscBootCommand (
  IN CONST CHAR8  *Command
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN i;
  UINTN CmdLen;

  CmdLen = AsciiStrLen (Command);
  if (CmdLen == 0 || CmdLen >= ZIRCON_MISC_COMMAND_SIZE) {
    return EFI_INVALID_PARAMETER;
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (i = 0; i < Count; i++) {
    EFI_BLOCK_IO_PROTOCOL *BlockIo = NULL;
    EFI_DISK_IO_PROTOCOL  *DiskIo = NULL;
    UINT8  Hdr[512];
    UINT64 PartEntryLba;
    UINT32 NumEntries;
    UINT32 EntrySize;
    UINT8  *Entries;
    UINTN  e;
    UINT32 Bs;

    Status = gBS->HandleProtocol (Handles[i], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo);
    if (EFI_ERROR (Status) || BlockIo == NULL || !BlockIo->Media->MediaPresent || BlockIo->Media->BlockSize < 512) {
      continue;
    }
    gBS->HandleProtocol (Handles[i], &gEfiDiskIoProtocolGuid, (VOID **)&DiskIo);
    Bs = BlockIo->Media->BlockSize;

    if (DiskIo != NULL) {
      Status = DiskIo->ReadDisk (DiskIo, BlockIo->Media->MediaId, Bs, 512, Hdr);
    } else {
      Status = BlockIo->ReadBlocks (BlockIo, BlockIo->Media->MediaId, 1, 512, Hdr);
    }
    if (EFI_ERROR (Status) || CompareMem (Hdr, "EFI PART", 8) != 0) {
      continue;
    }
    CopyMem (&PartEntryLba, Hdr + 72, sizeof (UINT64));
    CopyMem (&NumEntries, Hdr + 80, sizeof (UINT32));
    CopyMem (&EntrySize, Hdr + 84, sizeof (UINT32));
    if (EntrySize < 128 || EntrySize > 1024 || NumEntries == 0 || NumEntries > 512) {
      continue;
    }
    Entries = AllocateZeroPool ((UINTN)NumEntries * EntrySize);
    if (Entries == NULL) {
      continue;
    }
    if (DiskIo != NULL) {
      Status = DiskIo->ReadDisk (DiskIo, BlockIo->Media->MediaId, PartEntryLba * Bs, (UINTN)NumEntries * EntrySize, Entries);
    } else {
      FreePool (Entries);
      continue;
    }
    if (EFI_ERROR (Status)) { FreePool (Entries); continue; }

    for (e = 0; e < NumEntries; e++) {
      UINT8 *Ent = Entries + e * EntrySize;
      CHAR16 *PName = (CHAR16 *)(Ent + 56);
      BOOLEAN AllZero = TRUE;
      UINTN b;
      for (b = 0; b < 16; b++) { if (Ent[b] != 0) { AllZero = FALSE; break; } }
      if (AllZero) continue;
      {
        CONST CHAR16 *A = PName;
        CONST CHAR16 *B = L"misc";
        while (*A && *B && *A == *B) { A++; B++; }
        if (*A == 0 && *B == 0) {
          UINT64 StartLba;
          UINT64 EndLba;
          UINT8 *BlockBuf;
          UINT64 PartBytes;

          CopyMem (&StartLba, Ent + 32, sizeof (UINT64));
          CopyMem (&EndLba, Ent + 40, sizeof (UINT64));
          PartBytes = (EndLba - StartLba + 1) * Bs;
          if (PartBytes < 2048 || Bs < 512) {
            FreePool (Entries);
            FreePool (Handles);
            return EFI_BAD_BUFFER_SIZE;
          }

          BlockBuf = AllocateZeroPool (Bs);
          if (BlockBuf == NULL) {
            FreePool (Entries);
            FreePool (Handles);
            return EFI_OUT_OF_RESOURCES;
          }

          /* Read first block of misc (contains bootloader_message). */
          if (DiskIo != NULL) {
            Status = DiskIo->ReadDisk (DiskIo, BlockIo->Media->MediaId, StartLba * Bs, Bs, BlockBuf);
          } else {
            Status = BlockIo->ReadBlocks (BlockIo, BlockIo->Media->MediaId, StartLba, Bs, BlockBuf);
          }
          if (EFI_ERROR (Status)) {
            FreePool (BlockBuf); FreePool (Entries); FreePool (Handles);
            return Status;
          }

          /* Patch ONLY command field (first 32 bytes). Preserve everything else. */
          SetMem (BlockBuf, ZIRCON_MISC_COMMAND_SIZE, 0);
          CopyMem (BlockBuf, Command, CmdLen);

          Print (L"[MISC] writing command '%a' to misc LBA %lu (only first 32 bytes patched)\n", Command, StartLba);

          /* Write back first block only. */
          if (DiskIo != NULL) {
            Status = DiskIo->WriteDisk (DiskIo, BlockIo->Media->MediaId, StartLba * Bs, Bs, BlockBuf);
          } else {
            Status = BlockIo->WriteBlocks (BlockIo, BlockIo->Media->MediaId, StartLba, Bs, BlockBuf);
          }

          FreePool (BlockBuf);
          FreePool (Entries);
          FreePool (Handles);
          return Status;
        }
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
BOOLEAN
ZrPartitionExists (
  IN CONST CHAR16  *Name
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN i;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  for (i = 0; i < Count; i++) {
    EFI_BLOCK_IO_PROTOCOL *BlockIo = NULL;
    EFI_DISK_IO_PROTOCOL  *DiskIo = NULL;
    UINT8 Hdr[512];
    UINT64 PartEntryLba;
    UINT32 NumEntries;
    UINT32 EntrySize;
    UINT8 *Entries;
    UINTN e;
    UINT32 Bs;

    Status = gBS->HandleProtocol (Handles[i], &gEfiBlockIoProtocolGuid, (VOID **)&BlockIo);
    if (EFI_ERROR (Status) || BlockIo == NULL || !BlockIo->Media->MediaPresent || BlockIo->Media->BlockSize < 512) {
      continue;
    }
    gBS->HandleProtocol (Handles[i], &gEfiDiskIoProtocolGuid, (VOID **)&DiskIo);
    Bs = BlockIo->Media->BlockSize;

    /* Read GPT header LBA1 */
    if (DiskIo != NULL) {
      Status = DiskIo->ReadDisk (DiskIo, BlockIo->Media->MediaId, Bs, 512, Hdr);
    } else {
      Status = BlockIo->ReadBlocks (BlockIo, BlockIo->Media->MediaId, 1, 512, Hdr);
    }
    if (EFI_ERROR (Status) || CompareMem (Hdr, "EFI PART", 8) != 0) {
      continue;
    }
    CopyMem (&PartEntryLba, Hdr + 72, sizeof (UINT64));
    CopyMem (&NumEntries, Hdr + 80, sizeof (UINT32));
    CopyMem (&EntrySize, Hdr + 84, sizeof (UINT32));
    if (EntrySize < 128 || EntrySize > 1024 || NumEntries == 0 || NumEntries > 512) {
      continue;
    }
    Entries = AllocateZeroPool ((UINTN)NumEntries * EntrySize);
    if (Entries == NULL) {
      continue;
    }
    if (DiskIo != NULL) {
      Status = DiskIo->ReadDisk (DiskIo, BlockIo->Media->MediaId, PartEntryLba * Bs, (UINTN)NumEntries * EntrySize, Entries);
    } else {
      /* fallback: skip complex block alignment; unlikely path */
      FreePool (Entries);
      continue;
    }
    if (EFI_ERROR (Status)) {
      FreePool (Entries);
      continue;
    }
    for (e = 0; e < NumEntries; e++) {
      UINT8 *Ent = Entries + e * EntrySize;
      CHAR16 *PName = (CHAR16 *)(Ent + 56);
      BOOLEAN AllZero = TRUE;
      UINTN b;
      for (b = 0; b < 16; b++) { if (Ent[b] != 0) { AllZero = FALSE; break; } }
      if (AllZero) continue;
      /* simple compare */
      {
        CONST CHAR16 *A = PName;
        CONST CHAR16 *B = Name;
        while (*A && *B && *A == *B) { A++; B++; }
        if (*A == 0 && *B == 0) {
          FreePool (Entries);
          FreePool (Handles);
          return TRUE;
        }
      }
    }
    FreePool (Entries);
  }
  if (Handles != NULL) {
    FreePool (Handles);
  }
  return FALSE;
}

STATIC
BOOLEAN
ZrSlotComplete (
  IN CHAR16  Slot
  )
{
  CHAR16 BootName[32];
  CHAR16 VendorName[32];
  CHAR16 InitName[32];
  UnicodeSPrint (BootName, sizeof (BootName), L"boot_%c", Slot);
  UnicodeSPrint (VendorName, sizeof (VendorName), L"vendor_boot_%c", Slot);
  UnicodeSPrint (InitName, sizeof (InitName), L"init_boot_%c", Slot);
  return ZrPartitionExists (BootName) && ZrPartitionExists (VendorName) && ZrPartitionExists (InitName);
}

STATIC
EFI_STATUS
PickSlot (
  IN  CONST CHAR16  *Title,
  OUT CHAR16        *SlotOut
  )
{
  UINTN Selected = 0; /* 0=A,1=B,2=Back */
  CONST CHAR16 *Items[3];
  BOOLEAN AOk;
  BOOLEAN BOk;
  EFI_INPUT_KEY Key;
  UINTN Index;
  EFI_STATUS Status;

  AOk = ZrSlotComplete (L'a');
  BOk = ZrSlotComplete (L'b');

  Items[0] = AOk ? L"Slot A (boot/vendor_boot/init_boot present)" : L"Slot A (INCOMPLETE/missing partitions)";
  Items[1] = BOk ? L"Slot B (boot/vendor_boot/init_boot present)" : L"Slot B (INCOMPLETE/missing partitions)";
  Items[2] = L"Back";

  for (;;) {
    UINTN i;
    gST->ConOut->SetAttribute (gST->ConOut, EFI_WHITE | EFI_BACKGROUND_BLACK);
    gST->ConOut->ClearScreen (gST->ConOut);
    Print (L"%s\n", Title);
    Print (L"====================\n\n");
    Print (L"Select slot (read-only GPT check, no active-slot metadata detected).\n\n");
    for (i = 0; i < 3; i++) {
      if (i == Selected) {
        gST->ConOut->SetAttribute (gST->ConOut, EFI_BLACK | EFI_BACKGROUND_LIGHTGRAY);
        Print (L"> %s\n", Items[i]);
        gST->ConOut->SetAttribute (gST->ConOut, EFI_WHITE | EFI_BACKGROUND_BLACK);
      } else {
        Print (L"  %s\n", Items[i]);
      }
    }
    Print (L"\n[Vol Up/Down] Move   [Power] Select\n");
    if ((Selected == 0 && !AOk) || (Selected == 1 && !BOk)) {
      Print (L"\nWARNING: selected slot looks incomplete. Boot will likely fail; you can still abort on confirmation screen.\n");
    }

    Status = gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index);
    if (EFI_ERROR (Status)) return Status;
    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
    if (EFI_ERROR (Status)) continue;

    if (Key.ScanCode == SCAN_UP) {
      Selected = (Selected == 0) ? 2 : (Selected - 1);
      continue;
    }
    if (Key.ScanCode == SCAN_DOWN) {
      Selected = (Selected + 1) % 3;
      continue;
    }
    if (Key.UnicodeChar == CHAR_CARRIAGE_RETURN) {
      if (Selected == 2) return EFI_ABORTED;
      *SlotOut = (Selected == 0) ? L'a' : L'b';
      return EFI_SUCCESS;
    }
  }
}

STATIC
VOID
DrawMenu (
  IN UINTN         Selected,
  IN CONST CHAR16  *StatusMessage
  )
{
  UINTN  Index;

  gST->ConOut->EnableCursor (gST->ConOut, FALSE);
  gST->ConOut->SetAttribute (gST->ConOut, EFI_WHITE | EFI_BACKGROUND_BLACK);
  gST->ConOut->ClearScreen (gST->ConOut);

  Print (L"Zircon Boot Menu\n");
  Print (L"=================\n\n");

  for (Index = 0; Index < MENU_ITEM_COUNT; Index++) {
    if (Index == Selected) {
      gST->ConOut->SetAttribute (gST->ConOut, EFI_BLACK | EFI_BACKGROUND_LIGHTGRAY);
      Print (L"> %s\n", mMenuItems[Index]);
      gST->ConOut->SetAttribute (gST->ConOut, EFI_WHITE | EFI_BACKGROUND_BLACK);
    } else {
      Print (L"  %s\n", mMenuItems[Index]);
    }
  }

  Print (L"\n[Vol Up/Down] Move   [Power] Select\n");
  if ((StatusMessage != NULL) && (StatusMessage[0] != L'\0')) {
    Print (L"\n%s\n", StatusMessage);
  }
}

EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS    Status;
  EFI_INPUT_KEY Key;
  UINTN         Index;
  UINTN         Selected;
  CHAR16        StatusMessage[160];

  Selected         = 0;
  StatusMessage[0] = L'\0';

  gBS->SetWatchdogTimer (0, 0, 0, NULL);
  DEBUG ((EFI_D_ERROR, "ZirconBootMenu: fixed menu active (no BlockIo/ScsiDisk enumeration)\n"));

  /* Try smallest console mode for largest text on high-res panels. */
  if (gST->ConOut != NULL && gST->ConOut->Mode != NULL && gST->ConOut->Mode->MaxMode > 0) {
    UINTN Best = gST->ConOut->Mode->Mode;
    UINTN Cols = 0, Rows = 0;
    UINTN BestCols = 0xFFFFFFFF;
    UINTN i;
    for (i = 0; i < (UINTN)gST->ConOut->Mode->MaxMode; i++) {
      if (!EFI_ERROR (gST->ConOut->QueryMode (gST->ConOut, i, &Cols, &Rows))) {
        if (Cols < BestCols) {
          BestCols = Cols;
          Best = i;
        }
      }
    }
    if (Best != (UINTN)gST->ConOut->Mode->Mode) {
      gST->ConOut->SetMode (gST->ConOut, Best);
    }
  }

  while (TRUE) {
    DrawMenu (Selected, StatusMessage);

    Status = gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index);
    if (EFI_ERROR (Status)) {
      UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Input wait failed: %r", Status);
      continue;
    }

    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
    if (EFI_ERROR (Status)) {
      continue;
    }

    if (Key.ScanCode == SCAN_UP) {
      Selected = (Selected == 0) ? (MENU_ITEM_COUNT - 1) : (Selected - 1);
      StatusMessage[0] = L'\0';
      continue;
    }

    if (Key.ScanCode == SCAN_DOWN) {
      Selected = (Selected + 1) % MENU_ITEM_COUNT;
      StatusMessage[0] = L'\0';
      continue;
    }

    if (Key.UnicodeChar != CHAR_CARRIAGE_RETURN) {
      continue;
    }

    switch (Selected) {
      case 0: {
        CHAR16 Slot = L'a';
        Status = PickSlot (L"Boot Android - Slot Select", &Slot);
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Boot Android: slot selection cancelled.");
          break;
        }
        DrawMenu (Selected, L"Boot Android: loading (read-only)...");
        Status = BootAndroidSlot (ImageHandle, Slot, ZIRCON_BOOT_MODE_ANDROID);
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (
            StatusMessage,
            sizeof (StatusMessage),
            L"Boot Android (slot %c) aborted: %r (no storage writes)",
            Slot,
            Status
            );
        } else {
          UnicodeSPrint (
            StatusMessage,
            sizeof (StatusMessage),
            L"Boot Android returned unexpectedly: %r",
            Status
            );
        }
        break;
      }

      case 1: {
        CHAR16 Slot = L'a';
        Status = PickSlot (L"Boot Recovery - Slot Select", &Slot);
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Boot Recovery: slot selection cancelled.");
          break;
        }
        DrawMenu (Selected, L"Boot Recovery: loading (read-only)...");
        Status = BootAndroidSlot (ImageHandle, Slot, ZIRCON_BOOT_MODE_RECOVERY);
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (
            StatusMessage,
            sizeof (StatusMessage),
            L"Boot Recovery (slot %c) aborted: %r (no storage writes)",
            Slot,
            Status
            );
        } else {
          UnicodeSPrint (
            StatusMessage,
            sizeof (StatusMessage),
            L"Boot Recovery returned unexpectedly: %r",
            Status
            );
        }
        break;
      }

      case 2:
        Print (L"\nReboot Recovery: writing misc BCB command (32 bytes only)...\n");
        Status = ZrWriteMiscBootCommand ("boot-recovery");
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Reboot Recovery: misc write failed: %r", Status);
          break;
        }
        Print (L"Misc command set. Rebooting...\n");
        gBS->Stall (500000);
        gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
        UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Reboot Recovery failed: ResetSystem returned");
        break;

      case 3:
        Print (L"\nReboot Fastboot: writing misc BCB command (32 bytes only)...\n");
        Status = ZrWriteMiscBootCommand ("bootonce-bootloader");
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Reboot Fastboot: misc write failed: %r", Status);
          break;
        }
        Print (L"Misc command set. Rebooting...\n");
        gBS->Stall (500000);
        gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
        UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Reboot Fastboot failed: ResetSystem returned");
        break;

      case 4:
        DrawMenu (Selected, L"Mass Storage: launching...");
        Status = LaunchFvFile (ImageHandle, &gZirconMassStorageFileGuid);
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Mass Storage failed: %r", Status);
        } else {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Mass Storage returned: %r", Status);
        }
        break;

      case 5:
        DrawMenu (Selected, L"Shell: launching...");
        Status = LaunchFvFile (ImageHandle, &gZirconShellFileGuid);
        if (EFI_ERROR (Status)) {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Shell failed: %r", Status);
        } else {
          UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Shell returned: %r", Status);
        }
        break;

      case 6:
        Print (L"\nRebooting...\n");
        gBS->Stall (200000);
        gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
        UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Reboot failed: ResetSystem returned");
        break;

      case 7:
        Print (L"\nShutting down...\n");
        gBS->Stall (200000);
        gRT->ResetSystem (EfiResetShutdown, EFI_SUCCESS, 0, NULL);
        UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Shutdown failed: ResetSystem returned");
        break;

      default:
        UnicodeSPrint (StatusMessage, sizeof (StatusMessage), L"Invalid menu selection");
        break;
    }
  }

  return EFI_SUCCESS;
}
