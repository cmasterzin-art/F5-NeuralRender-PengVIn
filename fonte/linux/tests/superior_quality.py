"""Superior Scaling regression test. Requires NumPy, Vulkan and tests/superior.sh build.

Set SO and F5_MODEL as for superior.sh. The fake adapter supplies a deterministic
edit and flicker. This measures the filter, not the quality of a neural model.
"""
import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np


TESTS = Path(__file__).resolve().parent
ADAPTER = TESTS.parent / "obj" / "fake_amd.so"


def scene(path):
    y, x = np.mgrid[:1080, :1920]
    light = (125 + 30 * np.cos((x + y) / 5) + np.cos(y * .7) * 36 * np.sin(x * 1.1)
             + np.sin(x * .45 - y) * 13)
    np.stack([light, light * .84, light * .78], -1).astype("uint8").tofile(path)


def measure(directory, scale, moving, preset):
    name = f"{scale}-{'pan' if moving else 'still'}-{preset}"
    motion = "pan=2.5 object=-2.5 jitter=0" if moving else "pan=0 object=0 jitter=1"
    args = (f"swapchain=1 amd={ADAPTER} at=0:size=384x216 samples=2 "
            f"wires=4 posts=2 fine=0.33 dump=10 {motion}")
    run = subprocess.run(
        ["bash", TESTS / "superior.sh", directory, name, directory / "scene.rgb24",
         "34", args, "Transfer=11", f"SuperiorScalingPreset={preset}", "SuperiorAtNative=true",
         f"WorkingScale={scale}", "Stability=0.6", "SuperiorDetailStrength=1",
         "WhitePointSource=0", "WhitePointScale=1.0", "WhitePointFromExposure=false"],
        env=dict(os.environ, F5_AMD_ADAPTER="1", FAKE_SHIMMER="0.06"),
        capture_output=True, text=True, check=True)
    log = (directory / f"{name}.log").read_text(errors="replace")
    label = "Strong" if preset == 11 else "Detail"
    if (" rc 0 " not in run.stdout or "frames 34 " not in log or "clean end" not in log
            or "nan/inf 0;" not in log or f"temporal stabilizer {label} at" not in log
            or "Validation Error" in log or "[error]" in log or "[warning]" in log):
        raise RuntimeError(run.stdout + run.stderr + log[-3000:])

    # 24 pairs of input / output, after ten frames to warm both histories.
    path = directory / f"{name}.u16"
    rgb = np.fromfile(path, dtype="<u2").reshape(24, 2, 216, 384, 3).astype("float32") / 65535
    path.unlink()
    y = (rgb[..., 0] + 2 * rgb[..., 1] + rgb[..., 2]) / 4
    # At 384 px, the entire scene moves left by one pixel in two frames.
    # Compare exact sample locations to avoid blurring either side.
    lag, offset = (2, -1) if moving else (1, 0)
    residual = y[lag:] - np.roll(y[:-lag], offset, axis=3)
    rms = np.sqrt(np.mean(residual[:, 1, 8:-8, 8:-8] ** 2))
    contrast = np.mean(np.abs(np.diff(y, axis=3)), axis=(0, 2, 3))
    return rms, contrast[1] / contrast[0]


def main():
    failed = False
    with tempfile.TemporaryDirectory() as tmp:
        directory = Path(tmp)
        scene(directory / "scene.rgb24")
        for scale in (.60, .67, .80, .90, 1.0):
            for moving in (False, True):
                strong, _ = measure(directory, scale, moving, 11)
                detail, contrast = measure(directory, scale, moving, 12)
                print(f"{scale:.0%} {'pan' if moving else 'still'}   "
                      f"RMS Strong {strong:.6f} Detail {detail:.6f}   "
                      f"Detail horizontal contrast / input {contrast:.1%}")
                # A blurred or flat output must not win by suppressing the signal.
                if not (0 < detail <= strong and contrast >= .90):
                    failed = True
    if failed:
        raise SystemExit("Superior Scaling temporal or contrast regression")


if __name__ == "__main__":
    main()
