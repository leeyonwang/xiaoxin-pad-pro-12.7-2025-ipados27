/** @file
  Open-source TB375FC XnuLz UEFI preloader.

  Decompresses LZMA-Alone `fatpart.lzma` and `kernel.lzma`, splices the kernel
  back into the in-memory FAT volume at KNULZ_KERNEL_OFF, exposes it as a
  read-only BlockIo RAM disk, loads DarwinBoot.efi if needed, and invokes
  UNIXNU_LOADER_PROTOCOL->Boot().

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Guid/FileInfo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/UniXNULoader.h>

#include "Layout.h"
#include "LzmaDecompressLibInternal.h"

#define XNULZ_KERNEL_ARGS    L"-v serial=3 timebase-hz=24000000 keepsyms=1 use_contiguous_hint=0"
#define XNULZ_RAM_BLOCK_SIZE 512

#define XNULZ_FATPART_PATH   L"\\EFI\\UniXNU\\Payloads\\fatpart.lzma"
#define XNULZ_KERNEL_LZ_PATH L"\\EFI\\UniXNU\\Payloads\\kernel.lzma"
#define XNULZ_DARWINBOOT_PATH L"\\EFI\\UniXNU\\Payloads\\DarwinBoot.efi"
#define XNULZ_KERNEL_PATH    L"\\EFI\\UniXNU\\kernel.macho"
#define XNULZ_RAMDISK_PATH   L"\\EFI\\UniXNU\\md0-test.dbr"

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH       Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} XNULZ_RAM_DEVICE_PATH;
#pragma pack()

STATIC XNULZ_RAM_DEVICE_PATH mRamDevicePath = {
  {
    { HARDWARE_DEVICE_PATH, HW_VENDOR_DP,
      { (UINT8)sizeof (VENDOR_DEVICE_PATH), (UINT8)(sizeof (VENDOR_DEVICE_PATH) >> 8) } },
    { 0x7A935FC1, 0x375F, 0x4C27, { 0x8B, 0x44, 0x24, 0xA4, 0x46, 0x00, 0x01, 0x02 } }
  },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 } }
};

STATIC UINT8                *mRamBase = NULL;
STATIC EFI_BLOCK_IO_MEDIA    mRamMedia;

STATIC
EFI_STATUS
EFIAPI
RamBlockReset (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN BOOLEAN                ExtendedVerification
  )
{
  (VOID)This;
  (VOID)ExtendedVerification;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
RamBlockRead (
  IN  EFI_BLOCK_IO_PROTOCOL  *This,
  IN  UINT32                 MediaId,
  IN  EFI_LBA                Lba,
  IN  UINTN                  BufferSize,
  OUT VOID                   *Buffer
  )
{
  (VOID)This;
  if (Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  if (MediaId != mRamMedia.MediaId) {
    return EFI_MEDIA_CHANGED;
  }
  if ((BufferSize % XNULZ_RAM_BLOCK_SIZE) != 0) {
    return EFI_BAD_BUFFER_SIZE;
  }
  if (Lba > mRamMedia.LastBlock ||
      (BufferSize / XNULZ_RAM_BLOCK_SIZE) > (mRamMedia.LastBlock + 1 - Lba)) {
    return EFI_INVALID_PARAMETER;
  }
  CopyMem (Buffer, mRamBase + (UINTN)(Lba * XNULZ_RAM_BLOCK_SIZE), BufferSize);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
RamBlockWrite (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN UINT32                 MediaId,
  IN EFI_LBA                Lba,
  IN UINTN                  BufferSize,
  IN VOID                   *Buffer
  )
{
  (VOID)This; (VOID)MediaId; (VOID)Lba; (VOID)BufferSize; (VOID)Buffer;
  return EFI_WRITE_PROTECTED;
}

STATIC
EFI_STATUS
EFIAPI
RamBlockFlush (
  IN EFI_BLOCK_IO_PROTOCOL  *This
  )
{
  (VOID)This;
  return EFI_SUCCESS;
}

STATIC EFI_BLOCK_IO_PROTOCOL mRamBlockIo = {
  EFI_BLOCK_IO_PROTOCOL_REVISION,
  &mRamMedia,
  RamBlockReset,
  RamBlockRead,
  RamBlockWrite,
  RamBlockFlush
};

STATIC
EFI_STATUS
ReadEntireFile (
  IN  EFI_FILE_PROTOCOL  *Root,
  IN  CONST CHAR16       *Path,
  OUT VOID               **BufferOut,
  OUT UINTN              *SizeOut
  )
{
  EFI_FILE_PROTOCOL  *File = NULL;
  EFI_FILE_INFO      *Info = NULL;
  UINTN              InfoSize = sizeof (EFI_FILE_INFO) + 256;
  UINTN              ReadSize;
  VOID               *Buf = NULL;
  EFI_STATUS         Status;

  *BufferOut = NULL;
  *SizeOut = 0;

  Status = Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Info = AllocatePool (InfoSize);
  if (Info == NULL) {
    File->Close (File);
    return EFI_OUT_OF_RESOURCES;
  }
  Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, Info);
  if (Status == EFI_BUFFER_TOO_SMALL) {
    FreePool (Info);
    Info = AllocatePool (InfoSize);
    if (Info == NULL) {
      File->Close (File);
      return EFI_OUT_OF_RESOURCES;
    }
    Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, Info);
  }
  if (EFI_ERROR (Status)) {
    FreePool (Info);
    File->Close (File);
    return Status;
  }
  if (Info->FileSize == 0 || Info->FileSize > (512ULL << 20)) {
    FreePool (Info);
    File->Close (File);
    return EFI_BAD_BUFFER_SIZE;
  }
  ReadSize = (UINTN)Info->FileSize;
  FreePool (Info);

  Buf = AllocatePool (ReadSize);
  if (Buf == NULL) {
    File->Close (File);
    return EFI_OUT_OF_RESOURCES;
  }
  Status = File->Read (File, &ReadSize, Buf);
  File->Close (File);
  if (EFI_ERROR (Status)) {
    FreePool (Buf);
    return Status;
  }
  *BufferOut = Buf;
  *SizeOut = ReadSize;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
DecompressLzmaInto (
  IN  CONST VOID  *Src,
  IN  UINTN       SrcSize,
  IN  UINT64      ExpectedSize,
  OUT VOID        *Dst
  )
{
  UINT32         OutSize = 0;
  UINT32         ScratchSize = 0;
  VOID           *Scratch = NULL;
  RETURN_STATUS  Rs;

  if (SrcSize < 13 || SrcSize > MAX_UINT32) {
    return EFI_COMPROMISED_DATA;
  }
  Rs = LzmaUefiDecompressGetInfo (Src, (UINT32)SrcSize, &OutSize, &ScratchSize);
  if (RETURN_ERROR (Rs) || (UINT64)OutSize != ExpectedSize) {
    Print (L"XNULZ: LZMA size mismatch got=%u want=%lu (rs=%r)\n", OutSize, ExpectedSize, Rs);
    return EFI_COMPROMISED_DATA;
  }
  if (ScratchSize > 0) {
    if (ScratchSize > (64U << 20)) {
      return EFI_COMPROMISED_DATA;
    }
    Scratch = AllocatePool (ScratchSize);
    if (Scratch == NULL) {
      return EFI_OUT_OF_RESOURCES;
    }
  }
  Rs = LzmaUefiDecompress (Src, SrcSize, Dst, Scratch);
  if (Scratch != NULL) {
    FreePool (Scratch);
  }
  if (RETURN_ERROR (Rs)) {
    Print (L"XNULZ: LZMA decompress failed (%r)\n", Rs);
    return EFI_COMPROMISED_DATA;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
XnuLzEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                       Status;
  EFI_LOADED_IMAGE_PROTOCOL        *LoadedImage = NULL;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *OuterFs = NULL;
  EFI_FILE_PROTOCOL                *OuterRoot = NULL;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *InnerFs = NULL;
  EFI_FILE_PROTOCOL                *InnerRoot = NULL;
  EFI_HANDLE                       RamHandle = NULL;
  EFI_HANDLE                       LoaderHandle = NULL;
  UNIXNU_LOADER_PROTOCOL           *Loader = NULL;
  UNIXNU_LOADER_BOOT_REQUEST       Request;
  VOID                             *FatLz = NULL;
  UINTN                            FatLzSize = 0;
  VOID                             *KernelLz = NULL;
  UINTN                            KernelLzSize = 0;
  VOID                             *DarwinBootBuf = NULL;
  UINTN                            DarwinBootSize = 0;
  VOID                             *RamdiskBuf = NULL;
  UINTN                            RamdiskSize = 0;
  UINT32                           CheckSize = 0;
  UINT32                           CheckScratch = 0;

  (VOID)SystemTable;
  Print (L"\nXNULZ: TB375FC iPadOS27 XNU preloader start\n");

  if (KNULZ_VOLUME_SIZE == 0 || (KNULZ_VOLUME_SIZE % XNULZ_RAM_BLOCK_SIZE) != 0 ||
      KNULZ_KERNEL_OFF > KNULZ_VOLUME_SIZE ||
      KNULZ_KERNEL_SIZE > (KNULZ_VOLUME_SIZE - KNULZ_KERNEL_OFF)) {
    Print (L"XNULZ: invalid compiled Layout.h bounds\n");
    return EFI_INVALID_PARAMETER;
  }

  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&LoadedImage);
  if (EFI_ERROR (Status) || LoadedImage->DeviceHandle == NULL) {
    Print (L"XNULZ: LoadedImage failed: %r\n", Status);
    return EFI_ERROR (Status) ? Status : EFI_NOT_FOUND;
  }
  Status = gBS->HandleProtocol (LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&OuterFs);
  if (EFI_ERROR (Status)) {
    Print (L"XNULZ: outer SimpleFS failed: %r\n", Status);
    return Status;
  }
  Status = OuterFs->OpenVolume (OuterFs, &OuterRoot);
  if (EFI_ERROR (Status)) {
    Print (L"XNULZ: outer OpenVolume failed: %r\n", Status);
    return Status;
  }

  Status = ReadEntireFile (OuterRoot, XNULZ_FATPART_PATH, &FatLz, &FatLzSize);
  if (EFI_ERROR (Status)) {
    Print (L"XNULZ: failed reading %s: %r\n", XNULZ_FATPART_PATH, Status);
    OuterRoot->Close (OuterRoot);
    return Status;
  }
  Status = ReadEntireFile (OuterRoot, XNULZ_KERNEL_LZ_PATH, &KernelLz, &KernelLzSize);
  if (EFI_ERROR (Status)) {
    Print (L"XNULZ: failed reading %s: %r\n", XNULZ_KERNEL_LZ_PATH, Status);
    FreePool (FatLz);
    OuterRoot->Close (OuterRoot);
    return Status;
  }

  if (FatLzSize < 13 || RETURN_ERROR (LzmaUefiDecompressGetInfo (FatLz, (UINT32)FatLzSize, &CheckSize, &CheckScratch)) ||
      (UINT64)CheckSize != KNULZ_VOLUME_SIZE) {
    Print (L"XNULZ: fatpart.lzma header mismatch got=%u want=%lu\n", CheckSize, (UINT64)KNULZ_VOLUME_SIZE);
    FreePool (KernelLz);
    FreePool (FatLz);
    OuterRoot->Close (OuterRoot);
    return EFI_COMPROMISED_DATA;
  }
  if (KernelLzSize < 13 || RETURN_ERROR (LzmaUefiDecompressGetInfo (KernelLz, (UINT32)KernelLzSize, &CheckSize, &CheckScratch)) ||
      (UINT64)CheckSize != KNULZ_KERNEL_SIZE) {
    Print (L"XNULZ: kernel.lzma header mismatch got=%u want=%lu\n", CheckSize, (UINT64)KNULZ_KERNEL_SIZE);
    FreePool (KernelLz);
    FreePool (FatLz);
    OuterRoot->Close (OuterRoot);
    return EFI_COMPROMISED_DATA;
  }

  {
    EFI_PHYSICAL_ADDRESS  RamAddr = 0xFFFFFFFFULL;
    UINTN                 RamPages = EFI_SIZE_TO_PAGES ((UINTN)KNULZ_VOLUME_SIZE);
    Status = gBS->AllocatePages (AllocateMaxAddress, EfiBootServicesData, RamPages, &RamAddr);
    if (EFI_ERROR (Status)) {
      Status = gBS->AllocatePages (AllocateAnyPages, EfiBootServicesData, RamPages, &RamAddr);
    }
    if (EFI_ERROR (Status)) {
      Print (L"XNULZ: AllocatePages(%lu) failed: %r\n", (UINT64)KNULZ_VOLUME_SIZE, Status);
      FreePool (KernelLz);
      FreePool (FatLz);
      OuterRoot->Close (OuterRoot);
      return Status;
    }
    mRamBase = (UINT8 *)(UINTN)RamAddr;
  }

  Print (L"XNULZ: decompressing FAT (%lu B) + kernel (%lu B)...\n",
         (UINT64)KNULZ_VOLUME_SIZE, (UINT64)KNULZ_KERNEL_SIZE);
  Status = DecompressLzmaInto (FatLz, FatLzSize, KNULZ_VOLUME_SIZE, mRamBase);
  FreePool (FatLz);
  if (EFI_ERROR (Status)) {
    FreePool (KernelLz);
    OuterRoot->Close (OuterRoot);
    return Status;
  }
  Status = DecompressLzmaInto (KernelLz, KernelLzSize, KNULZ_KERNEL_SIZE, mRamBase + KNULZ_KERNEL_OFF);
  FreePool (KernelLz);
  if (EFI_ERROR (Status)) {
    OuterRoot->Close (OuterRoot);
    return Status;
  }

  ZeroMem (&mRamMedia, sizeof (mRamMedia));
  mRamMedia.MediaId = 1;
  mRamMedia.MediaPresent = TRUE;
  mRamMedia.ReadOnly = TRUE;
  mRamMedia.BlockSize = XNULZ_RAM_BLOCK_SIZE;
  mRamMedia.IoAlign = 1;
  mRamMedia.LastBlock = (KNULZ_VOLUME_SIZE / XNULZ_RAM_BLOCK_SIZE) - 1;

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &RamHandle,
                  &gEfiDevicePathProtocolGuid, &mRamDevicePath,
                  &gEfiBlockIoProtocolGuid, &mRamBlockIo,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    Print (L"XNULZ: InstallMultipleProtocolInterfaces failed: %r\n", Status);
    OuterRoot->Close (OuterRoot);
    return Status;
  }
  gBS->ConnectController (RamHandle, NULL, NULL, TRUE);

  Status = gBS->HandleProtocol (RamHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&InnerFs);
  if (EFI_ERROR (Status)) {
    Print (L"XNULZ: inner SimpleFS not bound on RAM disk: %r\n", Status);
    OuterRoot->Close (OuterRoot);
    return Status;
  }
  Status = InnerFs->OpenVolume (InnerFs, &InnerRoot);
  if (!EFI_ERROR (Status)) {
    Status = ReadEntireFile (InnerRoot, XNULZ_RAMDISK_PATH, &RamdiskBuf, &RamdiskSize);
    if (EFI_ERROR (Status)) {
      RamdiskBuf = NULL;
      RamdiskSize = 0;
    }
    InnerRoot->Close (InnerRoot);
  }

  Status = gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, (VOID **)&Loader);
  if (Status == EFI_NOT_FOUND) {
    Status = ReadEntireFile (OuterRoot, XNULZ_DARWINBOOT_PATH, &DarwinBootBuf, &DarwinBootSize);
    if (EFI_ERROR (Status)) {
      Print (L"XNULZ: failed reading %s: %r\n", XNULZ_DARWINBOOT_PATH, Status);
      OuterRoot->Close (OuterRoot);
      return Status;
    }
    Status = gBS->LoadImage (FALSE, ImageHandle, NULL, DarwinBootBuf, DarwinBootSize, &LoaderHandle);
    FreePool (DarwinBootBuf);
    if (EFI_ERROR (Status)) {
      Print (L"XNULZ: LoadImage(DarwinBoot) failed: %r\n", Status);
      OuterRoot->Close (OuterRoot);
      return Status;
    }
    Status = gBS->StartImage (LoaderHandle, NULL, NULL);
    if (EFI_ERROR (Status)) {
      Print (L"XNULZ: StartImage(DarwinBoot) failed: %r\n", Status);
      OuterRoot->Close (OuterRoot);
      return Status;
    }
    Status = gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, (VOID **)&Loader);
  }
  OuterRoot->Close (OuterRoot);
  if (EFI_ERROR (Status) || Loader == NULL) {
    Print (L"XNULZ: UniXNULoaderProtocol unavailable: %r\n", Status);
    return EFI_ERROR (Status) ? Status : EFI_NOT_FOUND;
  }

  ZeroMem (&Request, sizeof (Request));
  Request.Volume = RamHandle;
  Request.KernelPath = XNULZ_KERNEL_PATH;
  Request.BootArgs = XNULZ_KERNEL_ARGS;
  {
    /* UniXNU hands the menu entry args (Boot.c) to this image as LoadOptions. The
     * "Restart to Fastboot" menu entry starts us with "fastboot-once": tell XNU so it writes
     * the BCB command with its own UFS transport (UEFI has no storage driver) and resets. */
    CONST CHAR16  *Opt = (LoadedImage != NULL) ? (CONST CHAR16 *)LoadedImage->LoadOptions : NULL;
    UINTN          OptChars = (LoadedImage != NULL) ? (LoadedImage->LoadOptionsSize / sizeof (CHAR16)) : 0;
    STATIC CONST CHAR16 Token[] = L"fastboot-once";
    UINTN          TokenChars = 13;
    UINTN          At;
    UINTN          K;
    for (At = 0; (Opt != NULL) && (At + TokenChars <= OptChars); At++) {
      for (K = 0; (K < TokenChars) && (Opt[At + K] == Token[K]); K++) {
      }
      if (K == TokenChars) {
        STATIC CHAR16 FastbootArgs[] = XNULZ_KERNEL_ARGS L" tb375fc-fastboot-once=1";
        Request.BootArgs = FastbootArgs;
        break;
      }
    }
  }
  Request.Ramdisk = RamdiskBuf;
  Request.RamdiskSize = RamdiskSize;

  Print (L"XNULZ: handing off to DarwinBoot (ramdisk=%lu B)\n", (UINT64)RamdiskSize);
  Status = Loader->Boot (Loader, &Request);
  Print (L"XNULZ: DarwinBoot returned %r\n", Status);
  return Status;
}
