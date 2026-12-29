# F5 Neural Rendering for PengVIn (Linux), test build

[Português](README.pt-BR.md)

A Linux port of [JanBlade's F5](https://github.com/janblade/OptiScaler-F5-DLSSNR-Multipass) v0.1.43, hooked into PengVIn. This is a community project, not affiliated with JanBlade, PengVIn or NVIDIA.

## What you need

- **A GeForce RTX 40 or RTX 50 card.** Only the RTX 5070 has been tested. The others are experimental: before installing, the installer runs the network on your GPU and only continues if the result matches the 5070's. RTX 20, RTX 30 and AMD are not supported.
- PengVIn already installed and running the game, with its NVK driver and **DLSS** as the upscaler. This version builds on PengVIn `ea4357c8` and `8462b442`; on another one, the installer tells you if it doesn't fit.
- An up-to-date Linux (glibc 2.43 or newer), with `git`, `cargo`, `cc`, `glslangValidator`, `python3` and `numpy`.
- **Your own copy of `nvngx_dlssnr.dll`, version 310.9.16.** It is not included because it belongs to NVIDIA and can't be redistributed. The installer checks the version.

## Install

1. Download the ZIP from [Releases](https://github.com/cmasterzin-art/F5-NeuralRender-PengVIn/releases), extract it and put `nvngx_dlssnr.dll` in the folder.
2. Close the game and the launcher, open a terminal in the folder and run:

```bash
bash install.sh
```

It generates the network from the DLL, tests it on your GPU and builds PengVIn with F5. The build took about 6 minutes on a Ryzen 5 5500, and can take longer the first time. After that you can delete the folder.

Updating from an older version of this mod? Do the same with the new ZIP. Your settings are kept, and you don't need the DLL again.

## When PengVIn updates

PengVIn's updater only updates the official build, and then reopens that one, without F5. Close it and open **PengVIn with F5** from your app menu: it notices the new version and offers to reapply F5 before opening. If the new version doesn't fit, it tells you and the previous one keeps working. The window needs `kdialog`; without it, run this in a terminal:

```bash
~/.local/share/PengVIn-F5/f5-pengvin
```

## Use

Open **PengVIn with F5** from your app menu. The effect is on from the start: PengVIn's own **Neural Rendering** switch no longer matters here. In game, **Insert** opens the F5 menu, where **Enable Neural Rendering** turns the effect on and off. Your official PengVIn stays as it was, and your saves are shared.

- **NR Pass at** chooses where the effect runs. **Before Super Resolution** is the lightest. **After** and **Finished Picture** run at screen size and cost much more.
- Too slow? Use 1 pass, then **Before Super Resolution**, then a lower **Model resolution**.
- Still shimmering? Raise **Stability** (0.60 by default), just above **Pass 1**. If fast-moving things look soft, lower it.
- **Image > Override** and **Sharpness** sharpen the result. Start at 0.3 or 0.4: sharpening also brings back some shimmer.
- **Skin mask** finds skin with the network itself. **Skin texture** (1 by default, 0 turns it off) strengthens pores, wrinkles and relief on skin only. **Preview mask** shows what counts as skin, in white. If **Mask in use** says "colour", turn on **Read skin from the model**.
- Skin looks dirty or grainy? Lower **Skin texture**.
- Blotchy skin? Lower **Skin Structure** and **Local Structure** to 1.

## Known gaps

- Whether it works, and how fast, on anything other than the RTX 5070.
- Output to an HDR display has not been tested.
- There is still some light flickering, more so with **Structure Hint**, **Local Tone** or **Skin Structure** turned up.
- The skin mask can pick up small patches that are not skin, such as light clothes or wood.
- With 2 or more passes, a faint trail can remain behind moving things.
- **Faces only** in the input styles still finds skin by colour. **Tone and structure per region** and **Skin softening** are not available on Linux.
- **Fake HDR** in the Image tab does nothing on Linux yet.
- Optical F5Low, Superior Scaling with a private DLSS and "Run the model before Super Resolution" are not available on Linux.

## Report a problem

Open an issue with your GPU, resolution, the settings you used, what you saw, and the `GPU:` and `Time per pass` lines from the installer. If you can, add a screenshot and the newest log from `~/.local/state/PengVIn/runs/`. Read the log before sending it: its paths can contain your user name. Never attach the NVIDIA DLL.

## Remove

```bash
~/.local/share/PengVIn-F5/f5-pengvin --remove
```

## License

GPL-3.0. You can share this folder with its license files, **without** the DLL and without the `data` and `plan` files the installer generates. The source code is in `fonte/`, the PengVIn patch in `patch/`. Credits are in [CREDITS.md](CREDITS.md). Built with help from Claude (AI).
