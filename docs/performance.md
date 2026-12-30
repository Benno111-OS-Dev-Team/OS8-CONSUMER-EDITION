# OS performance optimization pass

This pass replaces repeated per-bit or per-window work in shared operating-system paths. The measurements below are isolated Linux-host CPU-time microbenchmarks using the production algorithms with controlled buffers and mock operating-system facilities. They are not measurements of boot time, disk throughput, interactive FPS, battery life, or application launch times on OS 8.

## Changes and measurements

The times are representative medians of repeated runs compiled with GCC/G++ at -O2; elapsed times in the table are milliseconds, not speedup claims for the whole OS.

| Workload | Previous | Optimized |
|---|---:|---:|
| RTL memory comparison, equal 256 KiB buffers (1,200 comparisons) | 225 | 25 |
| RTL 32-bit bitmap range counts (40 x 256 KiB) | 123 | 4.5 |
| RTL byte-aligned bitmap copies (40 x 256 KiB) | 312 | 0.21 |
| RTL 32-bit bitmap intersection (40 x 256 KiB) | 526 | 0.90 |
| RTL 64-bit full bitmap count (2,000 x 256 KiB) | 262 | 133 |
| NTFS contiguous allocation search (30 x 1 MiB allocation bitmap) | 215 | 40 |
| NTFS free extent assembly (30 x 8,000,000 clusters) | 2,644 | 27 |
| NTFS one-cluster allocation (200,000 searches on a free bitmap) | 45 | 17 |
| NTFS fragmented bitmap (5 searches on an alternating 1 MiB bitmap) | 40–76 | 7.3 |
| Cache manager dirty-page budget (2 million selections) | 169 | 46 |
| Cache manager sparse writeback-run selection (2 million runs) | 60 | 13 |
| DWM cached GDI surface frame lookup (128 windows, 3,000 frames) | 24 | 3.3 |
| DWM cached GDI surface frame lookup (1,024 windows, 150 frames) | 82 | 1.4 |

- **Runtime:** Whole-word prefix comparison on architectures using the portable C implementation, masked word-range counts, overlap-safe bulk byte copies, and word-level bitmap intersection. i386 retains its existing assembly memory comparison.
- **NTFS:** Contiguous allocation uses word masks to find adjacent free clusters and carries a free suffix across word and chunk boundaries. Extent assembly scans whole runs and limits a scan to the remaining allocation budget. The driver and Linux portable library share these algorithms; valid cluster ranges and maximum extent counts remain unchanged.
- **Cache manager:** Dirty-page budget selection counts pages once (again only if pins are excluded), still removes the lowest selected bits first, and finds contiguous runs with bit operations. The existing lock, flush, and failure-restoration rules remain unchanged.
- **DWM:** Each frame with more than 16 windows builds a bounded, open-addressed index of surface IDs. The GDI view and D3D surface/blur cache checks use the index, including generation checks where needed. Small frames retain linear lookup and wallpaper handling is unchanged.
- **Desktop:** Sidebar colors and GDI brushes are reused until system colors or high contrast change. Repeated identical layouts skip positioning children, and the sidebar avoids unnecessary whole-window redraws. In a mock repaint test, 8,000 rectangle fills required no new brushes or high-contrast queries after initialization.

## Experiments not retained

| Experiment | Outcome |
|---|---|
| Replace the 32-bit whole-bitmap byte count with software word population count | Within host timing variance; retained the existing 32-bit full-count loop. The 64-bit word count and faster range-count operation were retained. |
| Use an uncapped RTL free-run scan for every NTFS allocation | Fast on large extents but slower for one-cluster and alternating-fragmentation workloads. Replaced with bounded word-level extent selection and cross-word contiguous matching. |
| Hash every compositor frame, including small ones | Kept the linear lookup for frames with up to 16 windows to avoid unnecessary index setup. |

## Regression checks

The host tests rtl.bitmap_bulk_32, rtl.bitmap_bulk_64, rtl.compare_memory, ntfs.bitmap_scan, ntfs.bitmap_scan_portable, cc.dirty_bits, composition.frame_index, explorer.os_shell_layout and explorer.sidebar_palette cover the changed operations. Most of the new microbenchmarks accept --benchmark as an optional executable argument. Timings are intentionally not hard CI thresholds because the host is shared and absolute timing varies.

The cache-manager suite also passed all ten host test areas for 4 KiB, 16 KiB, and 64 KiB page configurations (184,023 checks and zero failures in total). The portable NTFS bitmap translation unit compiled and its allocation fixtures passed address and undefined-behavior checks. Bitmap, compositor, dirty-page and memory-comparison fixtures passed their targeted sanitizer runs. LeakSanitizer was disabled for the address-sanitized runs because the execution environment does not allow its process inspection.

A full target build, boot validation, real hardware profiling and Windows 11 API parity run were not available in the host environment. No kernel protections, writeback guarantees, driver compatibility checks, or OS branding/version settings were disabled as performance optimizations.
