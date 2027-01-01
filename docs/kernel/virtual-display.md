# OS 8 virtual display support

The PC builds include native virtual display providers for QEMU and VMware. They reuse the existing SoftGPU WDDM engine for rendering and use the adapters' own scanout protocols to show the resulting pixels. The initial implementation is experimental until it has been built and boot-tested on the corresponding devices.

| Model | PCI ID | Provider | Scope |
| --- | --- | --- | --- |
| QEMU standard VGA | 1234:1111 | qemuvga | Primary and secondary modern PCI VGA, linear framebuffer and mode setting |
| VirtIO GPU | 1af4:1050 | viogpu | Modern PCI transport, split control queue, 2D resource, guest backing, transfer and flush, one initial resolution |
| VMware SVGA II | 15ad:0405 | vmsvga | PCI index/value registers, framebuffer and FIFO UPDATE, optional hardware cursor and host-assisted GMR2 screen blits, one initial resolution |

The VirtIO protocol comes from [OASIS VirtIO 1.2, sections 2.7, 4.1 and 5.7](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html). SVGA II register and FIFO behavior comes from the published [VMware SVGA interface description](https://github.com/prepare/vmware-svga/blob/master/doc/svga_interface.txt) and its [register definitions](https://github.com/prepare/vmware-svga/blob/master/lib/vmware/svga_reg.h). Standard VGA uses the [QEMU Standard VGA specification](https://www.qemu.org/docs/master/specs/standard-vga.html).

SoftGPU renders into the virtual device's scanout. SoftGpuPlatformScanoutWritten signals a worker rather than waiting on hardware under a graphics spin lock. The worker submits a full-frame update at passive level. On stop, SoftGPU closes scanout rundown before the provider stops and joins the worker. VirtIO resets the device before freeing DMA memory; if reset does not acknowledge, the DMA allocation is retained instead of risking reuse. VMware drains or disables its FIFO and restores the original firmware display mode before unmapping its registers. A failed native startup leaves the existing BasicDisplay handoff rollback available; after login userinit reports actual display-device startup problems, identifying BasicDisplay when it is attached.

The initial providers support amd64 and i386 PCI machines with identity-mapped assigned BARs. VirtIO requires a modern PCI device with bus mastering enabled and no required DMA translation. One display, fixed startup resolution and software rendering are implemented. VMware uses a host alpha cursor and GMR2 DMA screen blits when the advertised device/FIFO capabilities and memory permit; otherwise it retains the legacy framebuffer path. The DMA staging memory is kept pinned until FIFO completion and acknowledged destruction; an unacknowledged release deliberately retains the pages. This accelerates scanout transfers and cursor composition, not application 3D rendering. Host 3D acceleration (VirGL/Venus/SVGA3D), dynamic guest modes, EDID and hotplug, additional heads, guest clipboard and integration agents, suspend/resume and migration are not implemented by these providers. The existing firmware framebuffer and other native device drivers remain separate.

## Boot and test with QEMU

The runner uses Q35, four vCPUs and a temporary snapshot by default. It selects KVM when accessible or TCG otherwise. It leaves network disconnected by default and supports existing VirtIO storage/network drivers when explicitly selected.

    python3 scripts/run-os8-qemu.py OS8.img --display virtio
    python3 scripts/run-os8-qemu.py OS8.img --display vmware --accel kvm
    python3 scripts/run-os8-qemu.py OS8.img --display std --disk-bus virtio
    python3 scripts/run-os8-qemu.py OS8.iso --display virtio --uefi-code /path/to/OVMF_CODE.fd --uefi-vars /path/to/OVMF_VARS.fd

With a built image, verify the OS logo and progress bar during startup, Device Manager binding of the intended provider, visible desktop rendering, mouse pointer, screen blanking and restart. Repeat with KVM and TCG, UEFI and BIOS where firmware supports the chosen device, and a real VMware guest using the SVGA II hardware. The host-native protocol tests simulate device responses and FIFO wraparound; they cannot establish actual VM compatibility.
