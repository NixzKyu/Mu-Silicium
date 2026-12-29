##
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = zircon
  PLATFORM_GUID                  = 5B3D8F21-7A64-4C9E-B02D-8E41C6A3F5D7
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/zirconPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = zirconPkg/zircon.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

!include MT6886Pkg/MT6886Pkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x40C00000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi Note 13 Pro+ 5G"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"zircon"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"Redmi_Note_13_Pro_Plus_5G_zircon"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"Redmi Note 13 Pro+ 5G"

  #
  # Simple Frame Buffer
  # Source (zircon.dts line 1997-2001, mblock-14-framebuffer):
  #   reg = <0x00 0xfd91f000 0x00 0x26e0000>  => base 0xfd91f000, size 0x26e0000
  # Panel: 1220x2712 (as specified by user; panel name in cmdline: panel-n16u-42-02-0a-dsc-vdo, zircon.dts line 101)
  # Stride/pitch evidence (lk_a.img dump, file offsets):
  #   0x0434cc/0x0435e0/...: mov #1220 (panel width used repeatedly)
  #   0x051a20: align routine (sub #31; and ~0x1f) => ALIGN_UP to 32 pixels
  #   0x0504bc: bl 0x51a20 (display config path calls align-32 routine)
  #   1220 aligned to 32px = 1248px; 1248*4BPP = 4992 bytes pitch.
  # Width = scanline pitch in pixels (SimpleFbDxe); VisibleWidth = actual panel width.
  #
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferAddress|0xfd91f000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferWidth|1248
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferHeight|2712
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferVisibleWidth|1220
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferLayers|3
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferPixelFormat|0   # user-requested BGRA (32bpp). SimpleFbDxe.c: 1=PixelRedGreenBlueReserved8BitPerColor, else=PixelBlueGreenRedReserved8BitPerColor
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0Base|0x14002000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0_2LBase|0x14003000

  #
  # Framebuffer console layout (SiliciumPkg FrameBufferSerialPortLib).
  # This lib computes stride from PcdFrameBufferWidth*BPP (assumes width==pitch).
  # Use pitch (1248 px) so console stride matches actual framebuffer pitch.
  # Visible panel width is 1220 (PcdMipiFrameBufferVisibleWidth above).
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1248
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2712
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

  #
  # USB: MT6375 on i2c5 (0x11280000), SSUSB IPPC (0x11203e00), the MTK XHCI
  # controller (0x11200000) and the U2 PHY (t-phy@11e40000).
  #
  gMediaTekTokenSpaceGuid.PcdI2cBase|0x11280000
  gMediaTekTokenSpaceGuid.PcdIppcBase|0x11203e00
  gMediaTekTokenSpaceGuid.PcdXhciBase|0x11200000
  gMediaTekTokenSpaceGuid.PcdU2PhyBase|0x11e40000
  gMediaTekTokenSpaceGuid.PcdPericfgAoBase|0x11036000

  #
  # UFS host controller (mainline mt6886.dtsi ufshci@112b0000).
  #
  gMediaTekTokenSpaceGuid.PcdUfsHostControllerBase|0x112b0000

  #
  # Keypad: KPD controller (kp@1c00e000) and SPMI PMIF (spmi@1c804000).
  #
  gMediaTekTokenSpaceGuid.PcdKeypadBase|0x1c00e000
  gMediaTekTokenSpaceGuid.PcdPmifBase|0x1c804000

  #
  # Boot Manager: no countdown for bring-up
  #
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|0

  #
  # Normal boot order. The keypad driver now provides Volume Up, so the
  # Boot Manager can be entered with Volume Up.
  #
  gSiliciumPkgTokenSpaceGuid.PcdUefiShellBootFirst|FALSE

  #
  # Boot log: error-only for the interactive Boot Manager. Use 0x8000104F
  # when UFS/link-up diagnostics are needed.
  #
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x8000004F

[LibraryClasses]
  #
  # Memory Libraries
  #
  MemoryMapLib|zirconPkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # Used by MtkUsbDxe to expose the XHCI as a non-discoverable PCI device.
  #
  NonDiscoverableDeviceRegistrationLib|MdeModulePkg/Library/NonDiscoverableDeviceRegistrationLib/NonDiscoverableDeviceRegistrationLib.inf

  #
  # Zircon keypad: volume-down on the MT6886 KPD, volume-up/power on MT6363.
  #
  KeypadDeviceLib|zirconPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf
  ErrataPatchesLib|zirconPkg/Library/ZirconErrataPatchesLib/ZirconErrataPatchesLib.inf

  #
  # Boot options (Shell removed for first boot).
  #
  PlatformBootOptionsLib|zirconPkg/Library/PlatformBootOptionsLib/PlatformBootOptionsLib.inf

  # SCSI/UFS support libs
  UefiScsiLib|MdePkg/Library/UefiScsiLib/UefiScsiLib.inf

  # UEFI Shell
  ShellLib|ShellPkg/Library/UefiShellLib/UefiShellLib.inf
  ShellCommandLib|ShellPkg/Library/UefiShellCommandLib/UefiShellCommandLib.inf
  HandleParsingLib|ShellPkg/Library/UefiHandleParsingLib/UefiHandleParsingLib.inf
  # OrderedCollectionLib|MdePkg/Library/BaseOrderedCollectionRedBlackTreeLib/BaseOrderedCollectionRedBlackTreeLib.inf

[Components]
!if $(USE_CUSTOM_DISPLAY_DRIVER) == 1
  #
  # Custom display: MT6886 LK handoff takeover (OVL fixup)
  #
  MT6886Pkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf
!endif

  #
  # ACPI tables (MADT/GTDT/FADT/DSDT) for Windows and ACPI-aware OSes.
  #
  zirconPkg/AcpiTables/AcpiTables.inf

  #
  # Mask every GIC source and disarm the EL1 architected timers just before
  # ExitBootServices, so Windows inherits a CPU with nothing armed
  # (port of yunluoPkg/Drivers/HandoffQuiesceDxe).
  #
  zirconPkg/Drivers/HandoffQuiesceDxe/HandoffQuiesceDxe.inf

  #
  # USB host: non-discoverable XHCI registration + stock XHCI driver
  #
  MdeModulePkg/Bus/Pci/NonDiscoverablePciDeviceDxe/NonDiscoverablePciDeviceDxe.inf
  MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf

  #
  # USB Reader, ex. FAT16/FAT32 Flashdisk (disabled: no USB storage access for now)
  #
  # MdeModulePkg/Bus/Usb/UsbBusDxe/UsbBusDxe.inf
  # MdeModulePkg/Bus/Usb/UsbMassStorageDxe/UsbMassStorageDxe.inf
  # Storage/partition disabled for first boot safety (avoid touching disk data)
  # MdeModulePkg/Universal/Disk/DiskIoDxe/DiskIoDxe.inf
  # MdeModulePkg/Universal/Disk/PartitionDxe/PartitionDxe.inf
  # FatPkg/EnhancedFatDxe/Fat.inf
  
  #
  # Keypad (volume down on KPD, volume up/power on MT6363) and its text input
  # front-end.
  #
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf
  
  #
  # NOTE (first boot): UFS/SCSI drivers and Shell intentionally removed.
  # MT6886Pkg UFS drivers are also excluded via DSC override below (see MT6886Pkg.dsc.inc).
  #

  #
  # UFS + SCSI stack (Internal Storage boot path)
  #
  MT6886Pkg/Drivers/MtkUfsDxe/MtkUfsDxe.inf
  MT6886Pkg/Drivers/MtkUfsPassThruDxe/UfsPassThruDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiBusDxe/ScsiBusDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiDiskDxe/ScsiDiskDxe.inf

  #
  # UEFI Shell
  #
  ShellPkg/Application/Shell/Shell.inf
