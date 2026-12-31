/** @file
  Minimal boot-options library for zircon.

  Registers only the fixed ZirconBootMenu application. Unlike the generic
  Silicium MsBootOptionsLib it does not register Internal/USB Storage,
  Pearl diagnostics, auto-enumerated BlockIo/ScsiDisk options, or any FAT
  log dump. It still calls EfiBootManagerConnectAll() so the UFS/SCSI and
  USB stacks are connected for the Shell, Mass Storage and later Android
  read-only boot stages, but it deliberately never calls
  EfiBootManagerRefreshAllBootOption().

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/PlatformBootOptionsLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include <Protocol/FirmwareVolume2.h>
#include <Protocol/LoadedImage.h>

STATIC
EFI_STATUS
BuildFixedMenuLoadOption (
  IN OUT EFI_BOOT_MANAGER_LOAD_OPTION  *BootOption,
  IN     CHAR8                         *Parameter
  )
{
  EFI_STATUS                         Status;
  EFI_DEVICE_PATH_PROTOCOL          *DevicePath;
  EFI_LOADED_IMAGE_PROTOCOL          *LoadedImage;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  FileNode;
  CHAR16                            *Description;
  UINTN                              DescriptionLength;
  EFI_GUID                          *MenuGuid;

  MenuGuid = PcdGetPtr (PcdBootManagerMenuFile);
  Status = GetSectionFromFv (
             MenuGuid,
             EFI_SECTION_USER_INTERFACE,
             0,
             (VOID **)&Description,
             &DescriptionLength
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: Failed to get menu UI name: %r\n", __FUNCTION__, Status));
    return Status;
  }

  EfiInitializeFwVolDevicepathNode (&FileNode, MenuGuid);

  Status = gBS->HandleProtocol (
                  gImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **)&LoadedImage
                  );
  if (EFI_ERROR (Status)) {
    FreePool (Description);
    return Status;
  }

  DevicePath = AppendDevicePathNode (
                 DevicePathFromHandle (LoadedImage->DeviceHandle),
                 (EFI_DEVICE_PATH_PROTOCOL *)&FileNode
                 );
  if (DevicePath == NULL) {
    FreePool (Description);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = EfiBootManagerInitializeLoadOption (
             BootOption,
             LoadOptionNumberUnassigned,
             LoadOptionTypeBoot,
             LOAD_OPTION_CATEGORY_APP | LOAD_OPTION_ACTIVE | LOAD_OPTION_HIDDEN,
             Description,
             DevicePath,
             (UINT8 *)Parameter,
             (Parameter != NULL) ? (UINT32)AsciiStrSize (Parameter) : 0
             );
  FreePool (DevicePath);
  FreePool (Description);
  return Status;
}

STATIC
EFI_STATUS
CreateFvBootOption (
  IN     EFI_GUID                     *FileGuid,
  IN     CHAR16                       *Description,
  IN OUT EFI_BOOT_MANAGER_LOAD_OPTION *BootOption,
  IN     UINT32                        Attributes
  )
{
  EFI_STATUS                         Status;
  EFI_DEVICE_PATH_PROTOCOL          *DevicePath;
  EFI_LOADED_IMAGE_PROTOCOL          *LoadedImage;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  FileNode;

  EfiInitializeFwVolDevicepathNode (&FileNode, FileGuid);

  Status = gBS->HandleProtocol (
                  gImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **)&LoadedImage
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  DevicePath = AppendDevicePathNode (
                 DevicePathFromHandle (LoadedImage->DeviceHandle),
                 (EFI_DEVICE_PATH_PROTOCOL *)&FileNode
                 );
  if (DevicePath == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = EfiBootManagerInitializeLoadOption (
             BootOption,
             LoadOptionNumberUnassigned,
             LoadOptionTypeBoot,
             Attributes,
             Description,
             DevicePath,
             NULL,
             0
             );
  FreePool (DevicePath);
  return Status;
}

STATIC
UINTN
RegisterFvBootOption (
  IN EFI_GUID  *FileGuid,
  IN CHAR16    *Description,
  IN UINTN      Position,
  IN UINT32     Attributes
  )
{
  EFI_STATUS                    Status;
  EFI_BOOT_MANAGER_LOAD_OPTION *BootOptions;
  EFI_BOOT_MANAGER_LOAD_OPTION  NewOption;
  UINTN                         OptionIndex;
  UINTN                         BootOptionCount;
  UINTN                         ResultOptionNumber;

  BootOptions = NULL;
  BootOptionCount = 0;

  Status = CreateFvBootOption (FileGuid, Description, &NewOption, Attributes);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: Failed to create FV option %s: %r\n", __FUNCTION__, Description, Status));
    return (UINTN)-1;
  }

  BootOptions = EfiBootManagerGetLoadOptions (&BootOptionCount, LoadOptionTypeBoot);
  OptionIndex = EfiBootManagerFindLoadOption (&NewOption, BootOptions, BootOptionCount);
  if (OptionIndex == (UINTN)-1) {
    Status = EfiBootManagerAddLoadOptionVariable (&NewOption, Position);
    if (EFI_ERROR (Status)) {
      DEBUG ((EFI_D_ERROR, "%a: Failed to add boot option %s: %r\n", __FUNCTION__, Description, Status));
      EfiBootManagerFreeLoadOption (&NewOption);
      EfiBootManagerFreeLoadOptions (BootOptions, BootOptionCount);
      return (UINTN)-1;
    }
  } else {
    NewOption.OptionNumber = BootOptions[OptionIndex].OptionNumber;
  }

  ResultOptionNumber = NewOption.OptionNumber;
  EfiBootManagerFreeLoadOption (&NewOption);
  EfiBootManagerFreeLoadOptions (BootOptions, BootOptionCount);
  return ResultOptionNumber;
}

EFI_STATUS
EFIAPI
MsBootOptionsLibGetDefaultBootApp (
  IN OUT EFI_BOOT_MANAGER_LOAD_OPTION  *BootOption,
  IN     CHAR8                         *Parameter
  )
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
MsBootOptionsLibGetBootManagerMenu (
  IN OUT EFI_BOOT_MANAGER_LOAD_OPTION  *BootOption,
  IN     CHAR8                         *Parameter
  )
{
  return BuildFixedMenuLoadOption (BootOption, Parameter);
}

VOID
EFIAPI
MsBootOptionsLibRegisterDefaultBootOptions (
  VOID
  )
{
  EFI_PLATFORM_BOOT_OPTION  *BootOption;
  UINT8                     BootOptionCount;
  UINT8                     Index;

  gBS->SetWatchdogTimer (0, 0, 0, NULL);
  DEBUG ((EFI_D_ERROR, "ZirconBootOptions: fixed menu only; no BlockIo/ScsiDisk enumeration\n"));

  BootOption      = NULL;
  BootOptionCount = 0;
  GetPlatformBootOptions (&BootOption, &BootOptionCount);

  for (Index = 0; Index < BootOptionCount; Index++) {
    RegisterFvBootOption (
      BootOption[Index].AppGuid,
      BootOption[Index].AppName,
      (UINTN)-1,
      BootOption[Index].LoadAttribute
      );
  }

  if (BootOption != NULL) {
    FreePool (BootOption);
  }

  // Connect storage/USB drivers without enumerating any boot options.
  EfiBootManagerConnectAll ();
}

EFI_BOOT_MANAGER_LOAD_OPTION *
EFIAPI
MsBootOptionsLibGetDefaultOptions (
  OUT UINTN  *OptionCount
  )
{
  if (OptionCount != NULL) {
    *OptionCount = 0;
  }

  return NULL;
}
