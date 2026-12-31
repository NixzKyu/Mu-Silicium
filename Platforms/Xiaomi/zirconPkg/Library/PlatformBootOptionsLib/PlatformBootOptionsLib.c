/** @file
  Platform boot options for the Xiaomi Redmi Note 13 Pro+ 5G (zircon).

  Exposes only the fixed ZirconBootMenu application as the platform boot
  option. The fixed menu replaces BDS/BlockIo/ScsiDisk auto-enumeration so
  raw UFS LUN entries ("UEFI SKhynix") cannot appear in the boot menu.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/MemoryAllocationLib.h>
#include <Library/PlatformBootOptionsLib.h>

//
// FILE_GUID of zirconPkg/Application/ZirconBootMenu/ZirconBootMenu.inf.
//
STATIC EFI_GUID  gZirconBootMenuFileGuid = {
  0x5A7E3C21, 0x9B4D, 0x4F86, { 0xA1, 0xE2, 0x7C, 0x3D, 0x5F, 0x6A, 0x8B, 0x90 }
};

/**
  Return the platform-specific boot options.

  @param[out] BootOption       Allocated array of boot options.
  @param[out] BootOptionCount  Number of entries in BootOption.
**/
VOID
GetPlatformBootOptions (
  OUT EFI_PLATFORM_BOOT_OPTION  **BootOption,
  OUT UINT8                     *BootOptionCount
  )
{
  EFI_PLATFORM_BOOT_OPTION  *Option;

  if ((BootOption == NULL) || (BootOptionCount == NULL)) {
    return;
  }

  *BootOption      = NULL;
  *BootOptionCount = 0;

  Option = AllocateZeroPool (sizeof (*Option));
  if (Option == NULL) {
    return;
  }

  Option->AppName       = L"Zircon Boot Menu";
  Option->AppGuid       = &gZirconBootMenuFileGuid;
  Option->LoadAttribute = LOAD_OPTION_ACTIVE;

  *BootOption      = Option;
  *BootOptionCount = 1;
}
