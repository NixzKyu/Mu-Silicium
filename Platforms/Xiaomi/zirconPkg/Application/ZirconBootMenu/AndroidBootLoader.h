/** @file
  Read-only Android GKI v4 boot loader for zircon (MT6886).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef ZIRCON_ANDROID_BOOT_LOADER_H_
#define ZIRCON_ANDROID_BOOT_LOADER_H_

#include <Uefi.h>

typedef enum {
  ZIRCON_BOOT_MODE_ANDROID  = 0,
  ZIRCON_BOOT_MODE_RECOVERY = 1
} ZIRCON_BOOT_MODE;

/**
  Boot Android/Recovery from selected slot (boot_<slot>/vendor_boot_<slot>/init_boot_<slot>).

  READ-ONLY: uses only BlockIo->ReadBlocks / DiskIo->ReadDisk.
  No partition writes. No ExitBootServices/jump before full in-memory
  verification and explicit on-device user confirmation.

  @param[in] ImageHandle  Image handle of the calling application.
  @param[in] Slot         Slot char: L'a' or L'b'.
  @param[in] Mode         Android or Recovery boot mode.

  @retval EFI_SUCCESS     Kernel was launched (does not return on success).
  @retval other           Boot aborted; caller may continue menu loop.
**/
EFI_STATUS
BootAndroidSlot (
  IN EFI_HANDLE       ImageHandle,
  IN CHAR16           Slot,
  IN ZIRCON_BOOT_MODE Mode
  );

#endif
