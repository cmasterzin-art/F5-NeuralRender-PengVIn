# F5 Neural Rendering for PengVIn (Linux), test build

[Português](README.pt-BR.md)

A Linux port of [JanBlade's F5](https://github.com/janblade/OptiScaler-F5-DLSSNR-Multipass) v0.1.43, hooked into PengVIn. This is a community project, not affiliated with JanBlade, PengVIn or NVIDIA.

## What you need

- **A GeForce RTX 40 or RTX 50 card.** It is developed on an RTX 5070, and a tester has run it on an RTX 5070 Ti. The others are experimental: before installing, the installer runs the network on your GPU and only continues if the result matches the 5070's. RTX 20 and RTX 30 are not supported.
- **Or a Radeon RX 7000 or RX 9000 card, still experimental.** See [AMD](#amd-experimental) below: the steps are different.
- PengVIn already installed and running the game, with its NVK driver and **DLSS** as the upscaler. This version was built for PengVIn 0.3.4 (`058be653`), the Jan 1 stable, and played on it (it also carries patches for `1188c08f`, `d0ee89f1` and `8462b442`); on another one, the installer tells you if it doesn't fit.
- An up-to-date Linux (glibc 2.43 or newer), with `git`, `cargo`, `cc`, `glslangValidator`, `python3` and `numpy`.
- **Your own copy of `nvngx_dlssnr.dll`, version 310.9.16.** It is not included because it belongs to NVIDIA and can't be redistributed. The installer checks the version.

## Install

1. Download the ZIP from [Releases](https://github.com/cmasterzin-art/F5-NeuralRender-PengVIn/releases), extract it and put `nvngx_dlssnr.dll` in the folder.
2. Close the game and the launcher, open a terminal in the folder and run:

```bash
bash install.sh
```

It generates the network and the **VI pretest** model from the DLL, tests the network on your GPU and builds PengVIn with F5. The build now uses every core (fewer if little memory is free). It took about 6 minutes on a Ryzen 5 5500 before that change, and can take longer the first time. After that you can delete the folder.

Updating from an older version of this mod? Do the same with the new ZIP. Your settings are kept. Coming from 0.4 or older, put the DLL in the folder one more time, because Preset A's network has to be generated from it. **VI pretest**, new in 0.6.5.1, also needs the DLL in the folder once; without it F5 installs as before, without that model.

## AMD (experimental)

**Testers have run this mod in the game on RX 9000 cards**, the last ones with 0.6.1 on an RX 9060 XT 16 GB, where the network runs normally. 0.6.2 makes the steps around the network lighter: fewer cache flushes and copies, and much smaller shaders. We expect about 1 to 1.5 ms less per pass at 1440p on that card, but that is an estimate. The change was checked with AMD's Mesa driver simulating RX 7000 and RX 9000 cards, which runs no graphics, and by running both cards' network kernels, emulated, on an RTX 5070: the picture is right for both, the same as before the change. It has **not run on a real AMD card yet**. Nobody has tried RX 7000 on a real card at all, so save your work first. On an RTX 5070 the network now reads and writes the pictures in place, which takes about 1% off each pass (measured) with the same picture, bit for bit.

On AMD, F5's menu and passes run around the network of [DLSSNR-AMD](https://gitlab.com/mochizuki0323/DLSSNR-AMD), by mochizuki0323, which PengVIn itself installs.

1. In the official PengVIn, open **Graphics Components** and install **Patched RADV** and **Neural rendering (DLSSNR-AMD)**. If it asks for your `nvngx_dlssnr.dll`, that is where it goes. Turn on an upscaler too.
2. Check that PengVIn's own Neural rendering works in the game. If it doesn't, F5 won't either.
3. Put a copy of your `nvngx_dlssnr.dll` (version 310.9.16) in the F5 folder too: the **VI pretest** model is built from it. Without it, F5 installs without that model.
4. Close everything and run `bash install.sh` in the F5 folder.
5. Open **PengVIn with F5** and leave **Neural Rendering** on in the launcher: on AMD that switch still matters. In game, **Insert** opens the F5 menu.

What differs from NVIDIA:

- **NR Pass at** has all three places since 0.5.8. **Before** and **After Super Resolution** work with FSR and with PengVIn's DLSS for AMD. With XeSS, use **Finished Picture**.
- It starts in **After Super Resolution**. To make it lighter, lower **Model resolution** with **Superior Scaling** (see [Superior Scaling](#superior-scaling)), then use Preset B, 1 pass, or **Before Super Resolution**. In a tester's log from an RX 9060 XT (0.5.9, Preset A), F5 took about 14.7 ms a frame with the network at 2560x1440 and about 6.4 ms at 1696x960.
- The network takes a while to build, the first time and whenever you change **Model resolution** or **Preset**. The picture stays as it is until then, and the menu says so.
- F5 now runs its own version of the network, made from DLSSNR-AMD's code. With it, **Memory**, **Reuse bottleneck** and the model's skin mask (**Skin texture**, **Clean skin shadows**, **Skin softening**, **Tone and structure per region**) work too. On the RX 9000 it is made from DLSSNR-AMD 0.1.2 and every level has them, also when PengVIn installed 0.1.1: the first time an optimized network runs, F5 makes its weights from the model you installed (110 to 150 MB for each Preset, in F5's `amd` folder). On the RX 7000, the levels with int4 layers (Preset A's optimized network at Balanced, Performance or Ultra; Preset B's at Ultra) now run in F5 too, if PengVIn's DLSSNR-AMD 0.1.1 has the files for them. If not, or if PengVIn installed another DLSSNR-AMD release, the optimized networks use PengVIn's DLSSNR-AMD, without these features.
- **Preset** A and B run the models you installed in PengVIn. If one is missing, the other runs.

When you report back, please say your card, your Mesa version, the FPS with NR on and off, and whether the picture looks right. The `F5-METER` lines of the log say how much of the time goes to each stage and, since 0.6.2, to each part of the network.

## When PengVIn updates

PengVIn's updater only updates the official build, and then reopens that one, without F5. Close it and open **PengVIn with F5** from your app menu: it notices the new version and offers to reapply F5 before opening. If the new version doesn't fit, it tells you and the previous one keeps working. The window needs `kdialog`; without it, run this in a terminal:

```bash
~/.local/share/PengVIn-F5/f5-pengvin
```

## Use

Open **PengVIn with F5** from your app menu. The effect is on from the start: PengVIn's own **Neural Rendering** switch no longer matters here (except on AMD). In game, **Insert** opens the F5 menu, where **Enable Neural Rendering** turns the effect on and off. Your official PengVIn stays as it was, and your saves are shared.

Since 0.6.1 the menu has two layouts, with PengVIn's own look:

- **Simple** opens first. It has the everyday settings: on and off, quality, style, strength, performance, the HUD and the menu itself, and it shows what Neural Rendering costs right now.
- **Advanced** is the complete menu, with every page and option. The red **Advanced** card at the top of **Status & Presets** opens it, and the **Simple** card in the same place goes back. Your choice is remembered.

The settings named below are in **Advanced**. The old small panel and the themes are still there, in the **Menu** tab. While the menu is open, a controller works too: D-pad, A, B, and L1/R1 to change tabs. It opens with **Insert** or, since 0.6.5, from the controller: hold **View** (Select, Share) and press the right stick. The same closes it, and **Menu** has a switch to turn that off. The game still gets the View press that starts it.

The menu can also be in Portuguese: it starts in English, and **Menu** > **Menu language** (in Advanced, **Misc**) switches it. Common gaming terms stay in English.

- **NR Pass at** chooses where the effect runs. **Before Super Resolution** is the lightest. **After** and **Finished Picture** run at screen size and cost much more.
- **Preset** chooses the network. **Preset A** is the larger, older one: it changes the scene and its lighting more, and costs about 70% more time per pass. **Preset B** is the newer, lighter one. **Default** runs B.
- **Local Tone** sets how much the scene's lighting changes, **Local Structure** the fine detail. Above 1, structure gets stronger on Preset A, but on Preset B it weakens the whole effect: keep it at 1 or less there and raise tone.
- **Quality** has five levels since 0.6.2: **High FP** (Finished Picture), **High**, **Medium**, **Low** and **Potato**. A click replaces the other Neural Rendering settings, the look included. F5LUT and Superior Scaling's stabilizer stay as they are.
- **Target FPS**, new in 0.6.5, in **Performance** in Simple: choose an FPS, and Neural Rendering works at 85% and then 70% of the size you chose while the game is below it. When there is room it goes back up. Style and strength do not change. It is off by default. It can only save part of what Neural Rendering costs, so it will not take a game that is far below 60 to 60, and the menu says when it has reached its limit. The FPS is the game's own, without frame generation's frames. On AMD it is experimental: the effect goes away for a few seconds at each change, at most once a minute.
- **Clean camera cuts**, new in 0.6.5 and on by default (in Advanced, **NR Options**): when the camera cuts and the game does not say so, Neural Rendering starts over, so the old scene does not show through the new one.
- Too slow? Pick a lower **Quality**, or use Preset B, 1 pass, then a lower **Model resolution** with **Superior Scaling**, then **Before Super Resolution**.
- Still shimmering? Raise **Stability** (0.60 by default), just above **Pass 1**. If fast-moving things look soft, lower it.
- Trails behind moving things? Lower **Memory** (0.85 by default), below **Stability**. Lower also weakens the effect; 1 is the strongest effect with the longest trail. **Local Structure** above 1 lengthens trails on Preset B.
- **Image > Override** and **Sharpness** sharpen the result. Start at 0.3 or 0.4: sharpening also brings back some shimmer.
- **Skin mask** finds skin with the network itself. **Skin texture** (1 by default, 0 turns it off) strengthens pores, wrinkles and relief on skin only. **Preview mask** shows what counts as skin, in white. If **Mask in use** says "colour", turn on **Read skin from the model**.
- **Clean skin shadows** (1 by default, 0 turns it off) removes the grain the network draws on skin in shadow. Still grainy? Lower **Skin texture**, or turn on **Skin softening**.
- **Tone and structure per region** gives skin and the rest of the picture their own strength.
- **Reuse bottleneck** (on by default) runs the slowest part of the network every other frame. Turn it off if fast motion looks soft.
- **Input style** changes the picture the network sees: **Watercolour**, **Smooth canvas** and **Structure hint**.
- **Compare & Debug** shows the game with and without the effect, side by side or with a wipe, and can hold a frame.
- **Image > Fake HDR**, **F5LUT** and the **Magnifier** also work with Neural Rendering off.
- Blotchy skin? Lower **Skin Structure** and **Local Structure** to 1.

## VI pretest

A second look for **Preset B**, new in 0.6.5.1, for NVIDIA and AMD cards. `bash install.sh` builds it from your DLL and turns it on, unless you had already chosen another model.

- To change it: **Advanced**, **Passes**, **Model weights**, **Preset B weights**. **Stock (the DLL's own)** is NVIDIA's model.
- It only works with **Preset B** or **Default**. Choosing a **Quality** level turns it off, because a level replaces the model too: pick **VI pretest** in the list again, with Preset B.
- It lifts the darkest areas a little in dark scenes.
- On AMD it runs on the plain Preset B network, whichever level you installed in PengVIn. If you use the optimized one, the network takes longer: about 5.3 ms instead of 4.2 ms at 1440p on an RX 9070 XT, by DLSSNR-AMD's own numbers. Choose **Stock** to go back. It was checked with the RX 9000's network emulated on an RTX 5070, and has **not run on a real AMD card yet**.
- It is **not our own training**: it is janblade's **RealPhoto-R7-EMA500** under another name, unchanged. It is for **non-commercial use only** and has its own terms, in `pesos/VI pretest/NOTICE.txt`.

## Superior Scaling

F5's best way to run the network at a lower resolution, now on NVIDIA and AMD. It is off by default.

1. On the **NR Input** page, lower **Model resolution** to about 67%.
2. On the **NR Output** page, set **Upscale Mode** to **Superior Scaling**.
3. Choose the **Temporal stabilizer**: **Light** (the default) or **Strong** give less shimmer, **Off** keeps more of the network's fine detail in motion. **Detail**, new in 0.6.2, steadies like Strong and also brings back the texture the network smooths away: pores, strands of hair, fabric. In **Simple** it is **Rebuild fine detail**.

On Windows the stabilizer is an NVIDIA DLSS of F5's own, which is not possible here. This port has its own instead, which needs no NVIDIA library. It is not DLSS and will not look exactly like the Windows version.

- Since 0.6.1 it runs with several passes (tested with 1, 2 and 3) and together with **Compress screen edges**. It does not run with **Reuse detail**: there **Matched residual** runs and the menu says why.
- **Detail** uses the same temporal filter as **Strong** and tracks luminance at output resolution to stabilize hair, vegetation and fine wires. It recovers texture present in the input that the network smoothed away. It works best at **Model resolution** from 60% to 100%.
- Start with **Detail strength** at 100%. At 0%, stabilization stays active and texture recovery is off. Above 100%, extra contrast can emphasize noise. Before Super Resolution, recovery uses only the current picture. When depth or motion is unreliable, the filter limits reuse of older frames to prevent trails.
- **Also at 100% and above** runs the stabilizer at full resolution too.
- It takes some video memory: at 1440p with 67%, about 80 MB more than **Matched residual** with the stabilizer off, and about 140 MB more with it on.

## Known gaps

- How fast it runs on anything other than the RTX 5070, and whether it works on cards nobody has tried.
- Output to an HDR display has not been tested.
- 0.6.5 has been checked on a test bench with an RTX 5070, and what is new in it has not been through a long game session yet. The target FPS has not run on a real AMD card, nor have the AMD changes of 0.6.2.
- PengVIn 0.3.4 has its own sharpening for DLSS and Apex NR. With **Before** or **After Super Resolution** it runs after F5, so the two add up. If the picture looks harsh, lower PengVIn's first.
- PengVIn's new **Apex NR** upscaler, added in `1188c08f`, has not been tried in a game with F5. The code lets **Before** and **After Super Resolution** run around it. If something looks wrong, use DLSS or **Finished Picture**.
- Games that upscale on a compute queue only work with **Finished Picture**; the log says so.
- There is still some light flickering, more so with **Structure Hint**, **Local Tone** or **Skin Structure** turned up.
- The skin mask can pick up small patches that are not skin, such as light clothes or wood.
- A faint trail can still remain behind moving things, more so with 2 or more passes.
- **Faces only** in the input styles still finds skin by colour.
- Upscaler, frame generation and frame rate are PengVIn's own here: F5's pages for them are shown greyed out.
- Optical F5Low, Superior Scaling's Direct DLSS SR and "Run the model before Super Resolution" are not available on Linux.

## Report a problem

In **Status & Presets**, **Create report** writes a text file to `reports/` in F5's folder, with your card, driver, settings and timings and without your user name or folders. Nothing is sent: read it and attach it. Open an issue with your GPU, resolution, the settings you used, what you saw, and the `GPU:` and `Time per pass` lines from the installer. If you can, add a screenshot and the newest log from `~/.local/state/PengVIn/runs/`. Read the log before sending it: its paths can contain your user name. Never attach the NVIDIA DLL.

## Remove

```bash
~/.local/share/PengVIn-F5/f5-pengvin --remove
```

## License

GPL-3.0, except `pesos/VI pretest`, which is for non-commercial use only and has its own notice. You can share this folder with its license files, **without** the DLL and without the `data`, `data-a`, `plan`, `plan-a`, `.f5` and `.amd.bin` files the installer generates. The source code is in `fonte/`, the PengVIn patch in `patch/`. Credits are in [CREDITS.md](CREDITS.md). Built with help from Claude (AI).
