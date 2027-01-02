/**
  Lenovo TB375FC (MediaTek MT6897 / Dimensity 8300) static memory map.

  Nothing in this file is inherited from another board: every address below
  comes from this unit. Sources, referred to as E1..E4:

    E1  hw-tmp/iomem.txt                live /proc/iomem (root adb, Android 16)
    E2  hw-tmp/decoded/live-fdt.dts     live device tree (dtc of /sys/firmware/fdt)
    E3  inputs/manifest.json            stock vendor_boot.img header parse
    E4  inputs/manifest.json +
        boot-and-dtbo-report.json       stock boot.img header parse

  DRAM is 8 GiB from 0x40000000 (E1: "40000000-4807ffff : System RAM" is the
  first interval, the map runs to 0x23fffffff).

  LK hands the image over at the kernel_addr of the stock vendor_boot header
  (E3: kernel_addr 0x40000000, ramdisk_addr 0x66f00000, tags_addr 0x47c80000,
  page_size 4096, cmdline "bootopt=64S3,32N2,64N2"), cross-checked against the
  live tree (E2 /chosen: linux,initrd-start 0x66f00000,
  linux,initrd-end 0x68b246ed). LK decompresses the gzip kernel field to
  0x40000000 and branches there, so the firmware volume starts at that address:

    0x40000000  FD_BASE, from Resources/Configs/tb375fc.toml [uefi_fd].base
    0x40400000  end of the 4 MiB FD == PcdCPUCoresStackBase
    0x40400000  UEFI stack, 0x40000
    0x40440000  DXE heap, up to the LK DTB reservation at 0x47c80000

  E1 proves the window is free: inside "40000000-4807ffff : System RAM" the
  only reserved runs start at 0x47c80000.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryMapLib.h>

//
// The FD window must start at the LK kernel_addr of the stock vendor_boot
// header (E3). Its length comes from PcdFdSize, and the UEFI stack begins where
// it ends, so nothing below is pinned to a particular FD size.
//
#define TB375FC_FD_BASE            0x40000000ULL
#define TB375FC_FD_AREA_END        0x47C00000ULL
#define TB375FC_STACK_SIZE         0x00040000ULL

STATIC
EFI_MEMORY_REGION_DESCRIPTOR
gMemoryDescriptor[] = {

  //
  // --- DRAM map generated from THIS unit (HA2BB2PJ) live data 2027-01-02 ---
  //
  // Sources: out/android_iomem/iomem.txt (full /proc/iomem, Android 16, root adb)
  //          out/android_iomem/fdt_summary.txt (live /sys/firmware/fdt: /memory
  //          reg = 0x40000000/0x200000000, 45 /reserved-memory nodes = 0.38 GiB)
  // Every System RAM interval of iomem is Conv (minus nested reserved holes); every
  // reserved interval is Reserv. [0x48180000, 0x240000000) is tiled with no gap and
  // no overlap. The previous table was the author's HA2CXN73 map: it left
  // 0x9FFFF000..0x130000000 and 0x23BC00000..0x240000000 undescribed and marked some
  // real reservations Conv (AEE LK, TEE secmem, MCUPM). Those are Reserv here.
  //

  {"UEFI FD",0x40000000,0x00800000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK}, // FD_BASE / FD_SIZE (rewritten at run time)
  {"UEFI Stack",0x40800000,0x00040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK}, // FD end (rewritten at run time)
  {"DXE Heap",0x40840000,0x073C0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK}, // FD end + stack .. 0x47c00000 (rewritten at run time)
  {"DDR Kernel Tail",0x47C00000,0x00080000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // 0x47c00000-0x47c7ffff
  {"LK DTB",0x47C80000,0x00400000, AddMem, SYS_MEM, SYS_MEM_CAP, Reserv, WRITE_BACK}, // 0x47c80000-0x4807ffff (LK dtb/tags)
  {"AEE Debug KInfo",0x48080000,0x00010000, AddMem, SYS_MEM, SYS_MEM_CAP, Reserv, WRITE_BACK}, // mblock-1
  {"PStore",0x48090000,0x000E0000, AddMem, SYS_MEM, SYS_MEM_CAP, Reserv, WRITE_BACK}, // mblock-2
  {"MiniRdDump",0x48170000,0x00010000, AddMem, SYS_MEM, SYS_MEM_CAP, Reserv, WRITE_BACK}, // mblock-3
  {"DDR RAM 01",0x048180000,0x00281000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x48180000-0x48400fff (2.50 MiB)
  {"Reserved 01",0x048401000,0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x48401000-0x48401fff (0.00 MiB)
  {"DDR RAM 02",0x048402000,0x003FE000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x48402000-0x487fffff (3.99 MiB)
  {"Reserved 02",0x048800000,0x00200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x48800000-0x489fffff (2.00 MiB)
  {"DDR RAM 03",0x048A00000,0x1E500000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x48a00000-0x66efffff (485.00 MiB)
  {"Boot Ramdisk",0x66F00000,0x04000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // LK vendor_boot ramdisk 0x66f00000-0x6aefffff (64 MiB; 53.2 MB payload fits)
  {"DDR RAM 04",0x06AF00000,0x050FE000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x6af00000-0x6fffdfff (80.99 MiB)
  {"Reserved 03",0x06FFFE000,0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x6fffe000-0x6fffefff (0.00 MiB)
  {"DDR RAM 05",0x06FFFF000,0x00001000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x6ffff000-0x6fffffff (0.00 MiB)
  {"Reserved 04",0x070000000,0x05000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x70000000-0x74ffffff (80.00 MiB)
  {"DDR RAM 06",0x075000000,0x07000000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x75000000-0x7bffffff (112.00 MiB)
  {"Reserved 05",0x07C000000,0x01230000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x7c000000-0x7d22ffff (18.19 MiB)
  {"DDR RAM 07",0x07D230000,0x00DD0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x7d230000-0x7dffffff (13.81 MiB)
  {"Reserved 06",0x07E000000,0x00800000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x7e000000-0x7e7fffff (8.00 MiB)
  {"DDR RAM 08",0x07E800000,0x00400000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x7e800000-0x7ebfffff (4.00 MiB)
  {"Reserved 07",0x07EC00000,0x01200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x7ec00000-0x7fdfffff (18.00 MiB)
  {"DDR RAM 09",0x07FE00000,0x00070000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x7fe00000-0x7fe6ffff (0.44 MiB)
  {"Reserved 08",0x07FE70000,0x00180000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x7fe70000-0x7ffeffff (1.50 MiB)
  {"DDR RAM 10",0x07FFF0000,0x0000B000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x7fff0000-0x7fffafff (0.04 MiB)
  {"Reserved 09",0x07FFFB000,0x00105000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x7fffb000-0x800fffff (1.02 MiB)
  {"DDR RAM 11",0x080100000,0x0CB00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x80100000-0x8cbfffff (203.00 MiB)
  {"Reserved 10",0x08CC00000,0x02120000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x8cc00000-0x8ed1ffff (33.13 MiB)
  {"DDR RAM 12",0x08ED20000,0x00030000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x8ed20000-0x8ed4ffff (0.19 MiB)
  {"Reserved 11",0x08ED50000,0x00B48000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x8ed50000-0x8f897fff (11.28 MiB)
  {"DDR RAM 13",0x08F898000,0x00068000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x8f898000-0x8f8fffff (0.41 MiB)
  {"Reserved 12",0x08F900000,0x00700000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x8f900000-0x8fffffff (7.00 MiB)
  {"DDR RAM 14",0x090000000,0x0F06F000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x90000000-0x9f06efff (240.43 MiB)
  {"Reserved 13",0x09F06F000,0x00F90000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x9f06f000-0x9fffefff (15.56 MiB)
  {"DDR RAM 15",0x09FFFF000,0x1EB01000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x9ffff000-0xbeafffff (491.00 MiB)
  {"Reserved 14",0x0BEB00000,0x01500000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0xbeb00000-0xbfffffff (21.00 MiB)
  {"DDR RAM 16",0x0C0000000,0x37000000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0xc0000000-0xf6ffffff (880.00 MiB)
  {"Reserved 15",0x0F7000000,0x01530000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0xf7000000-0xf852ffff (21.19 MiB)
  {"DDR RAM 17",0x0F8530000,0x00ED0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0xf8530000-0xf93fffff (14.81 MiB)
  {"Reserved 16",0x0F9400000,0x00300000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0xf9400000-0xf96fffff (3.00 MiB)
  {"DDR RAM 18",0x0F9700000,0x00100000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0xf9700000-0xf97fffff (1.00 MiB)
  {"Reserved 17",0x0F9800000,0x00280000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0xf9800000-0xf9a7ffff (2.50 MiB)
  {"DDR RAM 19",0x0F9A80000,0x00380000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0xf9a80000-0xf9dfffff (3.50 MiB)
  {"Reserved 18",0x0F9E00000,0x02200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0xf9e00000-0xfbffffff (34.00 MiB)
  {"DDR RAM 20",0x0FC000000,0x0012F000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0xfc000000-0xfc12efff (1.18 MiB)
  {"SLBC Shared",0xFC12F000,0x00040000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // mblock-44 platform-debug_slbc_shared 0xFC12F000-0xFC16EFFF
  {"Display Frame 0",0xFC16F000,0x014AA000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN}, // framebuffer frame 0 (LK-reserved 0xFC16F000-0xFFFFEFFF)
  {"Display Reserved",0xFD619000,0x029E6000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN}, // framebuffer frame 1 + 2 + tail (scanned out; serial console surface; name is load-bearing)
  {"DDR RAM 21",0x0FFFFF000,0x2FE21000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0xfffff000-0x12fe1ffff (766.13 MiB)
  {"Reserved 19",0x12FE20000,0x001E0000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x12fe20000-0x12fffffff (1.88 MiB)
  {"DDR RAM 22",0x130000000,0x06000000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x130000000-0x135ffffff (96.00 MiB)
  {"Reserved 20",0x136000000,0x0A000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x136000000-0x13fffffff (160.00 MiB)
  {"DDR RAM 23",0x140000000,0xF2110000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x140000000-0x23210ffff (3873.06 MiB)
  {"Reserved 21",0x232110000,0x08CF0000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x232110000-0x23adfffff (140.94 MiB)
  {"DDR RAM 24",0x23AE00000,0x00078000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x23ae00000-0x23ae77fff (0.47 MiB)
  {"Reserved 22",0x23AE78000,0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x23ae78000-0x23ae78fff (0.00 MiB)
  {"DDR RAM 25",0x23AE79000,0x00002000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK_XN}, // iomem System RAM 0x23ae79000-0x23ae7afff (0.01 MiB)
  {"Reserved 23",0x23AE7B000,0x05185000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK}, // iomem reserved 0x23ae7b000-0x23fffffff (81.52 MiB)

  //
  // --- Register windows ---------------------------------------------------
  //
  // Addresses and sizes are the reg properties of the corresponding /soc
  // nodes in E2; the trailing comment names the node.
  //
  {"GIC Distributor",    0x0C400000, 0x00040000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /interrupt-controller reg[0]
  {"GIC Redistributor",  0x0C440000, 0x00200000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /interrupt-controller reg[1]
  {"Top Ck Gen",         0x10000000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/topckgen@10000000
  {"Infra Cfg AO",       0x10001000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/infracfg-ao@10001000
  {"Pinctrl",            0x10005000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/pinctrl@10005000
  {"EMI",                0x10219000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/emi@10219000
  {"UART0",              0x11001000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/serial@11001000
  {"UART1",              0x11002000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/serial@11002000
  {"UFS Host",           0x112B0000, 0x00003000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/ufshci@112b0000
  {"UFS AO Cfg",         0x112B8000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/ufshci@112b0000 reg[1]
  {"UFS PDN Cfg",        0x112BB000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/ufshci@112b0000 reg[2]
  {"Display MMSYS",      0x14000000, 0x00020000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/dispsys-config@14000000
  {"SPMI Master",        0x1CC04000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/spmi@1cc04000 (pmif)
  // The hardware block is 0x100 bytes, but ArmConfigureMmu/updateRegionMapping
  // rejects any region whose start OR length is not 4 KiB aligned
  // ("regionStart:0x1c00a000 or RegionLength:0x100 are not page aligned",
  // "failed to configure MMU! status = invalid parameter", observed on the
  // first runnable firmware). The mapping is rounded up to one 4 KiB page;
  // 0x1C00A000-0x1C00AFFF does not collide with the Keypad at 0x1C00E000.
  {"WatchDog Timer",     0x1C00A000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}, // /soc/watchdog@1c00a000 (reg 0x100, page-rounded)
  {"Keypad",             0x1C00E000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO,   NS_DEVICE}  // /soc/kp@1c00e000
};
VOID
GetMemoryMap (
  OUT EFI_MEMORY_REGION_DESCRIPTOR **MemoryDescriptor,
  OUT UINT8                         *MemoryDescriptorCount)
{
  EFI_PHYSICAL_ADDRESS FdBase   = FixedPcdGet64 (PcdFdBaseAddress);
  UINT64               FdEnd    = FdBase + FixedPcdGet32 (PcdFdSize);
  UINT64               HeapBase = FdEnd + TB375FC_STACK_SIZE;

  //
  // The FD window comes from Resources/Configs/tb375fc.toml ([uefi_fd]); it
  // must stay inside the LK kernel window at the kernel_addr of the stock
  // vendor_boot header, below the LK DTB reservation at 0x47c80000.
  //
  ASSERT (FdBase == TB375FC_FD_BASE);
  ASSERT (FdEnd > FdBase);
  ASSERT (FdEnd == FixedPcdGet64 (PcdCPUCoresStackBase));
  ASSERT (HeapBase < TB375FC_FD_AREA_END);

  for (UINTN Index = 0; Index < ARRAY_SIZE (gMemoryDescriptor); Index++) {
    EFI_MEMORY_REGION_DESCRIPTOR *Region = &gMemoryDescriptor[Index];

    if (AsciiStrCmp (Region->Name, "UEFI FD") == 0) {
      Region->Address = FdBase;
      Region->Length  = FixedPcdGet32 (PcdFdSize);
    } else if (AsciiStrCmp (Region->Name, "UEFI Stack") == 0) {
      Region->Address = FdEnd;
    } else if (AsciiStrCmp (Region->Name, "DXE Heap") == 0) {
      Region->Address = HeapBase;
      Region->Length  = TB375FC_FD_AREA_END - HeapBase;
    }
  }

  // Pass Data
  *MemoryDescriptor      = gMemoryDescriptor;
  *MemoryDescriptorCount = ARRAY_SIZE (gMemoryDescriptor);
}
