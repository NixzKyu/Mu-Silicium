/** @file
  Zircon-specific winload transfer marker.

  This shellcode is injected into winload's TransferToKernel path.  It paints
  a 64 KiB block at the framebuffer base, waits, then branches to the original
  function.  The colour is deliberately written directly to the framebuffer so
  it does not depend on UEFI boot services.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/ErrataPatchesLib.h>

// Transfer marker disabled for normal boot; see backup in /tmp/opencode/zircon-marker-backup
STATIC UINT8 mTransferMarker[] = { 0 };


VOID
ApplyPlatformErrataPatches (
  IN EFI_PHYSICAL_ADDRESS Base,
  IN EFI_PHYSICAL_ADDRESS End
  )
{
  (VOID)Base;
  (VOID)End;
}

VOID
GetPlatformShellCode (
  OUT UINT8 **ShellCode,
  OUT UINTN  *ShellCodeSize
  )
{
  *ShellCode     = NULL;
  *ShellCodeSize = 0;
  (VOID)mTransferMarker;
}
