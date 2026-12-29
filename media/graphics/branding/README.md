# OS 8 brand assets

The logo is the original OS project logo from [OS-MASTER](https://github.com/Benno111-OS-Dev-Team/OS-MASTER/blob/main/logo.png).

| Asset | Purpose |
| --- | --- |
| [os8-logo.png](os8-logo.png) | Original four-color logo, transparent |
| [os8-banner-dark.png](os8-banner-dark.png) | Dark 1200×400 Consumer Edition banner |
| [os8-banner-light.png](os8-banner-light.png) | Light 1200×400 Consumer Edition banner |
| [os8-wordmark-dark.png](os8-wordmark-dark.png) | White wordmark on transparent canvas |
| [os8-wordmark-light.png](os8-wordmark-light.png) | Dark wordmark on transparent canvas |
| [os8-mark.svg](os8-mark.svg) | Self-contained scalable container for the OS logo |

Regenerate runtime artwork and banners with `scripts/render-os8-branding.sh` (ImageMagick 7, Node.js and DejaVu Sans). The generated Windows resources keep their existing resource filenames so resource consumers and upstream merges remain compatible.

The product display name is **OS 8**. **OS8** is the filename-safe name for disk and ISO artifacts. Existing internal build target names, service names, registry keys, and exported interfaces remain stable; they are not public product branding.
