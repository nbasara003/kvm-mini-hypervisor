# Mini Hypervisor (KVM)

A small hypervisor in C built directly on the Linux KVM API (`/dev/kvm` and `ioctl`), with no QEMU involved. It boots freestanding x86-64 guest programs in **64-bit long mode**, can run several VMs at once, and handles guests' I/O port writes to give them a console and file access.

The project is built in three stages, each in its own folder under `projekat/`:

| Stage | What it adds |
|---|---|
| `Version_A` | One VM in long mode, with configurable guest memory and page size (4 KB or 2 MB). The guest prints through port `0xE9`. |
| `Version_B` | Several VMs at once, each on its own `pthread` with its own vCPU. Port `0xEA` passes a guest pointer that the hypervisor translates (`KVM_TRANSLATE`) to print a whole string. |
| `Version_C` | File access for guests: `fopen`, `fread`, `fwrite` and `fclose` through a shared-memory request structure. Shared files are copy-on-write per VM. |

`projekat/Guest` is the empty starting template for a guest program.

## How it works

**Setting up the VM**
- Opens `/dev/kvm` and checks the API version.
- Creates the VM and maps the guest's physical memory with `mmap` and `KVM_SET_USER_MEMORY_REGION`.
- Creates a vCPU and maps its `kvm_run` structure.

**Long mode**
- Builds 4-level page tables (PML4, then PDPT, then PD, then PT) in guest memory.
  - **4 KB pages**: a full page table maps all of guest memory.
  - **2 MB pages**: page directory entries map memory directly, with the `PS` bit set.
- Sets `CR3`, `CR4.PAE`, `CR0.PE|PG` and `EFER.LME|LMA`.
- Sets up flat 64-bit code and data segments.
- Loads the raw guest image and starts executing at `RIP = 0`.

**Exit handling**
- A `KVM_RUN` loop handles each reason the guest stops: port I/O (`KVM_EXIT_IO`), `HLT` and shutdown.

**Guest I/O ports**

| Port | Purpose |
|---|---|
| `0xE9` | Write one character to the console |
| `0xEA` | Pass a guest virtual address. The hypervisor translates it and prints the string there. |
| `0x278` | File channel: the guest passes the address of a `file_chan` request (operation, file id, path, buffer, size, return code) |

**Files (Version_C)**
- Files are listed with `-f`, and a guest can only open files on that list.
- Every file starts out shared by all VMs. The first `fwrite` from a VM copies the file to a private `vmN_<name>` copy, so VMs never overwrite each other's data (copy-on-write).
- A mutex keeps host-side file operations from overlapping between VM threads.

## Build & run

Needs Linux on x86-64 with KVM enabled and access to `/dev/kvm`.

```bash
cd projekat/Version_C
make
sudo ./mini_hypervisor --memory 4 --page 2 -g guest.img -g guest1.img -f fajl1.txt -f ./flower.txt
```

| Option | Meaning |
|---|---|
| `-m`, `--memory` | Guest memory in MB (default 2) |
| `-p`, `--page` | Page size: `4` (KB) or `2` (MB) |
| `-g`, `--guest` | Guest image. Repeat it to start several VMs. |
| `-f`, `--file` | A file guests may access (Version_C). Repeat for more files. |

Guests are compiled with `-m64 -ffreestanding -fno-pic` and linked into a raw binary with `guest.ld`.

## References
- [Linux KVM API documentation](https://www.kernel.org/doc/html/latest/virt/kvm/api.html)
- [AMD64 Architecture Programmer's Manual, Vol. 2, Ch. 5 (Page Translation)](https://docs.amd.com/v/u/en-US/24593_3.43)
