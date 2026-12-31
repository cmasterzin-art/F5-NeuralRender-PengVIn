"""special.py <in.spv> <out.h>: the executor's shader with its switches as specialization constants, SpecId = the member's place in Params, in place of
loads from the constant buffer: the driver's compiler drops every other mode. SPDX-License-Identifier: GPL-3.0-only"""
import array, os, re, subprocess, sys, tempfile
SWITCHES = 'gMode gDebugView gPassthrough gCompareMode gCompareSwap gTransfer gReversibleMode gApplyModel gUseGameExposure gSkinProtection gShowSkinMask gMeterCopiesExposure gUseExposureWhitePoint gExposureTrimAnchorCount gExposureTrimPreview gInputEncoding gOriginalIsGameColour gDepthFadeFlags'.split()
run = lambda *a, text=None: subprocess.run(a, input=text, capture_output=True, text=True, check=True).stdout
t = run('spirv-dis', sys.argv[1]); at = {m[2]: int(m[1]) for m in re.finditer(r'OpMemberName %type_Params (\d+) "(\w+)"', t)}; chosen = {at[s]: s for s in SWITCHES}
ints = {m[1]: int(m[2]) for m in re.finditer(r'^\s*(%\w+) = OpConstant %u?int (\d+)$', t, re.M)}
chains = {m[1]: ints[m[2]] for m in re.finditer(r'^\s*(%\w+) = OpAccessChain %_ptr_Uniform_uint %Params (%\w+)$', t, re.M)}; used = set()
def load(m):
    k = chains.get(m[2])
    if k not in chosen: return m[0]
    used.add(k); return f'{m[1]} = OpCopyObject %uint %{chosen[k]}_is'
t = re.sub(r'(%\w+) = OpLoad %uint (%\w+)$', load, t, flags=re.M); assert used == set(chosen), [chosen[k] for k in set(chosen) - used]
names = ''.join(f'OpDecorate %{chosen[k]}_is SpecId {k}\n' for k in sorted(used)); values = ''.join(f'%{chosen[k]}_is = OpSpecConstant %uint 0\n' for k in sorted(used))
i = t.index('OpDecorate '); t = t[:i] + names + t[i:]; m = re.search(r'^\s*%uint = OpTypeInt 32 0\n', t, re.M); t = t[:m.end()] + values + t[m.end():]
with tempfile.TemporaryDirectory() as d:
    f = os.path.join(d, 'out.spv'); subprocess.run(['spirv-as', '--target-env', 'vulkan1.1', '-', '-o', f], input=t, text=True, check=True); subprocess.run(['spirv-val', '--target-env', 'vulkan1.1', '--relax-block-layout', '--scalar-block-layout', f], check=True); words = array.array('I', open(f, 'rb').read())
with open(sys.argv[2], 'w') as o: o.write(f'static const uint32_t dlssnr_switches[] = {{ {", ".join(map(str, sorted(used)))} }}; // words of DlssNrConstants, and SpecIds\nstatic const uint32_t dlssnr_special_spv[] = {{\n{",".join(map(str, words))}\n}};\n')
