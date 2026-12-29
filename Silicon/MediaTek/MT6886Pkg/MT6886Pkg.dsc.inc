##
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  #
  # Timer
  #
  USE_PHYSICAL_TIMER                         = 1

!include SiliciumPkg/SiliciumPkg.dsc.inc

[BuildOptions]
  #
  # -mstrict-align: the AArch64 runs with alignment checking enabled
  # (SCTLR.A=1) and the default CLANGPDB flags let the compiler emit
  # unaligned accesses for structs it assumes aligned (e.g. MBR/GPT
  # partition records), which traps. The vendor tree always built with
  # -mstrict-align; restore it here.
  #
  *_*_AARCH64_CC_FLAGS = -march=armv8.2-a+crypto+rcpc -mstrict-align

[PcdsFixedAtBuild]
  #
  # ACPI
  #
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemTableId|0x202036383836544D # "MT6886  "
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemRevision|0x6886

  #
  # CPU
  #
  gArmPlatformTokenSpaceGuid.PcdCoreCount|1
  gArmPlatformTokenSpaceGuid.PcdClusterCount|2

  #
  # GIC (source: zircon.dts line 387)
  # reg = <0x00 0x0c400000 0x00 0x40000 0x00 0x0c440000 0x00 0x200000>
  #
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x0C400000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x0C440000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"MediaTek Dimensity 7200-Ultra"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorPartNumber|"MT6886"

[LibraryClasses]
  #
  # SEC Libraries
  #
  PlatformSecLib|MT6886Pkg/Library/PlatformSecLib/PlatformSecLib.inf

[Components]
  #
  # Storage: MediaTek UFS host controller + generic UFS pass-thru
  #
  # Disabled for zircon first-boot safety (no storage access)
  # MT6886Pkg/Drivers/MtkUfsDxe/MtkUfsDxe.inf
  # MT6886Pkg/Drivers/MtkUfsPassThruDxe/UfsPassThruDxe.inf
  # MT6886Pkg/Drivers/ZirconUfsDiagDxe/ZirconUfsDiagDxe.inf
  MT6886Pkg/Drivers/ZirconKeypadDxe/ZirconKeypadDxe.inf
  MT6886Pkg/Drivers/ZirconPmicKeysDxe/ZirconPmicKeysDxe.inf

  #
  # USB host: MediaTek platform bring-up (MT6375 + SSUSB)
  #
  MT6886Pkg/Drivers/MtkUsbDxe/MtkUsbDxe.inf
