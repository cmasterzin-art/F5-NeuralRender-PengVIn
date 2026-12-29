#!/usr/bin/env python3
"""Widens the range of the white point in F5's Vulkan shader, from 0.01..4096 to 0.000001..1000000.

A scene in physical light has a white point past 4096: clamped, the network is given a white picture and changes nothing.
Usage: white_range.py <F5's precompile folder>. Edits the SPIR-V and its header; a second run changes nothing. GPL-3.0."""
import pathlib, re, subprocess, sys
folder = pathlib.Path(sys.argv[1]); spv = folder / "DlssNr_Shader_Vk.spv"; header = folder / "DlssNr_Shader_Vk.h"
text = subprocess.run(["spirv-dis", "--raw-id", str(spv)], check=True, capture_output=True, text=True).stdout
low = re.search(r"^ *(%\d+) = OpConstant (%\d+) 0\.00999999978$", text, re.M); flt = low[2]
high = re.search(rf"^ *(%\d+) = OpConstant {flt} 4096$", text, re.M)
if not high: sys.exit("white_range: no upper limit in the shader")
clamp = re.compile(rf"(OpExtInst {flt} %1 FClamp %\d+) {low[1]} {high[1]}$", re.M); found = len(clamp.findall(text))
if not found and "OpConstant %s 1000000" % flt in text: print("white_range: already done"); sys.exit()
if found != 6: sys.exit(f"white_range: {found} limits, 6 were expected")
bound = max(int(x) for x in re.findall(r"%(\d+)", text)) + 1
text = text.replace(high[0], f"{high[0]}\n%{bound} = OpConstant {flt} 9.99999997e-07\n%{bound + 1} = OpConstant {flt} 1000000", 1)
text = clamp.sub(rf"\1 %{bound} %{bound + 1}", text)
subprocess.run(["spirv-as", "--preserve-numeric-ids", "--target-env", "spv1.0", "-", "-o", str(spv)], input=text, check=True, text=True)
subprocess.run(["spirv-val", "--target-env", "vulkan1.1", "--scalar-block-layout", str(spv)], check=True)
data = spv.read_bytes()
rows = ",\n".join("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 12]) for i in range(0, len(data), 12))
header.write_text("#pragma once\n\ninline static const unsigned char dlssnr_spv[] = {\n" + rows + "\n};\n")
print(f"white_range: {found} limits widened")
