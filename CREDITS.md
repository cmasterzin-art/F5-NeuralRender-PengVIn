# Credits

| Project | Author | License | Used for |
|---|---|---|---|
| [F5 / OptiScaler-F5-DLSSNR-Multipass](https://github.com/janblade/OptiScaler-F5-DLSSNR-Multipass) v0.1.43 (48a5c9ef) | JanBlade | GPL-3.0 | Menu, settings, presets and pass executor |
| OptiScaler | OptiScaler project | GPL-3.0 | Base of F5 |
| PengVIn (8462b442, d0ee89f1, 1188c08f) | PengVIn project | GPL-3.0 | The program that the patch in `patch/` applies to |
| [DLSSNR-AMD](https://gitlab.com/mochizuki0323/DLSSNR-AMD) (191b97b) | mochizuki0323 | MIT | DLL reading tools in `rede/`, controls and network math. On AMD cards, the network: F5's own version in `f5/neural/amd/` is built from its source (RX 7000: 94190508, 0.1.1; RX 9000: abefa733, 0.1.2, with its two `.delta` files; both with PengVIn's RDNA3 patch) with the changes in `fonte/linux/amd/`, and some levels use the copy PengVIn installs |
| OpenDLSS-NR-AMD (48b850f) | maan | MIT | Reference for the network math |

Full notices are in `licencas/`. LUT credits are in each `.cube` file.

The Neural Rendering (DLSS) model belongs to NVIDIA Corporation. No NVIDIA weights, DLLs or programs are in this repository. DLSS and NVIDIA are trademarks of NVIDIA Corporation.
