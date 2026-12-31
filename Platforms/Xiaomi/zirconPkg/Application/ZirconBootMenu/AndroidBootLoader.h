/** @file
  Read-only Android GKI v4 boot loader for zircon (MT6886).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef ZIRCON_ANDROID_BOOT_LOADER_H_
#define ZIRCON_ANDROID_BOOT_LOADER_H_

#include <Uefi.h>

/**
  Boot Android from selected slot (boot_<slot>/vendor_boot_<slot>/init_boot_<slot>).

  READ-ONLY: uses only BlockIo->ReadBlocks / DiskIo->ReadDisk.
  No partition writes. No ExitBootServices/jump before full in-memory
  verification and explicit on-device user confirmation.

  @param[in] ImageHandle  Image handle of the calling application.
  @param[in] Slot         Slot char: L'a' or L'b'.

  @retval EFI_SUCCESS     Kernel was launched (does not return on success).
  @retval other           Boot aborted; caller may continue menu loop.
**/
EFI_STATUS
BootAndroidSlot (
  IN EFI_HANDLE  ImageHandle,
  IN CHAR16      Slot
  );

#endif
