# Verbose startup

Choose **Startup options > Verbose startup** from the OS boot menu to replace the boot logo with a scrolling local log for that boot. Alternatively, press F10 on the OS entry and add the standalone option `VERBOSEBOOT` to its load options.

The loader normalizes the choice to `VERBOSEBOOT BOOTLOG NODEBUG`. Conflicting screen-suppression and debugger options are removed. Unlike the Debugging profile, verbose startup does not enable the kernel debugger, serial or network debug transports, or crash relay. An already configured firmware console can have its own output policy.

The loader prints its startup trace locally. The kernel replays the available timestamped log ring when the boot video driver is ready, then follows new output with a bounded DPC-driven viewer. It temporarily accepts all debug-print levels, records initialization milestones and successful and failed driver loads, and restores normal filtering when graphics takes ownership. It never takes the display back from a graphics driver. If no boot display is available, startup proceeds normally with boot logging still enabled.

The existing `lastboot.log` retains kernel diagnostics on the boot volume when storage is ready. The `BOOTLOG` flag also records driver results in `%SystemRoot%\ntbtlog.txt`. The console cannot show messages compiled out of the selected build, messages before the log ring is available, or user-mode service logs that are not emitted to the ring. Older bytes overwritten before display are explicitly marked. The option remains experimental until the resulting disk image is boot-tested under BIOS and UEFI.
