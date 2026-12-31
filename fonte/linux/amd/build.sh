#!/usr/bin/env bash
# build.sh <DLSSNR-AMD's source at 94190508 with PengVIn's rdna3.patch: for RDNA3> <out = ../../f5/neural/amd> [sets = kept between runs]: F5's own AMD
# network. <that folder>-0.1.2 has the source at abefa733 with the same patch, without its part for nr_device_features.hpp: for RDNA4. A copy of each gets F5's changes; out: a library for each generation, every kernel once (spv/), `sets` (which file goes where) and frame.spv.
set -e; D=$(dirname "$(realpath "$0")"); SRC=$(realpath "$1"); OUT=$(realpath -m "${2:-$D/../../f5/neural/amd}"); W=$(mktemp -d); trap 'rm -rf -- "$W"' EXIT; SETS=$(realpath -m "${3:-$W/sets}")
for a in 3 4; do
  cp -r --reflink=auto -- "$SRC$([ $a = 3 ] || echo -0.1.2)" "$W/nr$a"
  cd "$W/nr$a"
  patch -p1 --fuzz=0 -s < "$D/pipelines-em-paralelo.patch"
  if [[ $a == 3 ]]; then patch -p1 --fuzz=0 -s < "$D/rdna3-stream.patch"; fi
  python3 "$D/aplicar.py" .
  python3 "$D/tune.py" "$a"
  cp "$D"/f5_net.{cpp,h} "$D/pipeline_budget.hpp" linux/src/core/
  [ -e toolchain/glslang/bin/glslang ] || { mkdir -p toolchain/glslang/bin; ln -s "$(command -v glslang || command -v glslangValidator)" toolchain/glslang/bin/glslang; }
done

# A previous build's "temporal" directory alone does not prove that its
# kernels are complete or match this source and compiler.
set -o pipefail
key=$({
    for a in 3 4; do
        cd "$W/nr$a"
        if [[ $a == 3 ]]; then
            glslangValidator --version
            sha256sum windows/build/build_aco_network.py
            src=(windows/shaders/rdna3 windows/shaders/passes)
        else
            toolchain/glslang/bin/glslang --version
            sha256sum linux/build/build_network.py
            src=(linux/shaders/rdna4 linux/shaders/passes)
        fi
        find "${src[@]}" -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
    done
} | sha256sum | cut -d' ' -f1)
SETS=$SETS/$key
one() {
    local a=$1 n=$2 s=linux/build/build_network.py
    cd "$W/nr$a"
    [[ $a == 4 ]] || s=windows/build/build_aco_network.py
    python3 -I "$s" rdna"$a" ${n:+--network "$n"} --out "$SETS/rdna$a/${n:-base}" > "$W/$a-$n.log" 2>&1 || {
        tail -20 "$W/$a-$n.log"; exit 255;
    }
}
export -f one
export SETS W
export NR_SHADER_JOBS=${NR_SHADER_JOBS:-1}
if [[ ! -f "$SETS/.complete" ]]; then
    mkdir -p "$SETS"/rdna{3,4}
    {
        for n in "" CC_SMALL_FP8_OPTIMIZED CC_SMALL_FP8_OPTIMIZED-{performance,ultra} \
                 CC_SILVER_AARDWOLD_OPTIMIZED CC_SILVER_AARDWOLD_OPTIMIZED-{balanced,performance,ultra}; do
            echo "3 $n"
        done
        for n in "" CC_SMALL_FP8_OPTIMIZED CC_SILVER_AARDWOLD_OPTIMIZED; do echo "4 $n"; done
    } | xargs -P "${F5_AMD_JOBS:-4}" -I{} bash -ec 'one {}'
    touch "$SETS/.complete"
fi
# F5's kernels must be other ones than those they are made from: a change that did not reach a network's own path would compile all the same
for t in "$SETS"/rdna[34]/*/temporal; do for k in "$t"/f5_*.spv; do n=${k##*/f5_}; ! cmp -s "$k" "$t/../g_$n" || { echo "$k: F5's change is not in it"; exit 1; }; done; done
set --; source "$W/nr4/linux/build/arch/rdna4.sh"; rm -rf -- "$OUT.novo"; mkdir -p "$OUT.novo/spv"
F=("${NR_PRODUCT_DEFINES[@]}" -std=c++17 -O2 -w -DNDEBUG -DNR_NO_MAIN=1 -DNR_INT4=1 -Ilinux/src/core -fPIC -fvisibility=hidden $F5_AMD_FLAGS); jobs=()
for a in 3 4; do cd "$W/nr$a"; for f in f5_net nr_native_plan; do g++ "${F[@]}" -ffile-prefix-map="$W/nr$a"=. $([ $a = 4 ] || echo -DNR_ARCH_RDNA3=1) -c linux/src/core/$f.cpp -o "$W/$a-$f.o" & jobs+=($!); done; done; for j in "${jobs[@]}"; do wait $j; done
for a in 3 4; do g++ -shared -s -Wl,-z,defs -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL "$W/$a"-*.o -o "$OUT.novo/libf5_rdna$a.so" -lvulkan -pthread; done
python3 - "$SETS" "$OUT.novo" <<'P'
import hashlib, pathlib, shutil, sys
S, O = map(pathlib.Path, sys.argv[1:]); lines = []
files = [(f, *f.relative_to(S).parts) for f in sorted(p for p in S.glob('rdna[34]/*/**/*') if p.is_file())]
# The passes around the network are the same on both generations; RDNA3's own script does not make them
files += [(f, 'rdna3', 'base', 'runtime', f.name) for f in sorted((S / 'rdna4/base/runtime').iterdir()) if not (S / 'rdna3/base/runtime').exists()]
for f, kind, net, *rest in files:
    name = hashlib.sha256(f.read_bytes()).hexdigest()[:20] + f.suffix; to = O / 'spv' / name
    if not to.exists(): shutil.copyfile(f, to)
    lines.append(f"{kind} {'' if net == 'base' else net + '/'}shaders/{'/'.join(rest)} {name}\n")
(O / 'sets').write_text(''.join(lines)); print(len(lines), 'arquivos,', len(list((O / 'spv').iterdir())), 'diferentes')
P
for n in CC_SMALL_FP8 CC_SILVER_AARDWOLD; do cp -- "$SRC-0.1.2/linux/data/${n}_OPTIMIZED/${n}_OPTIMIZED.delta" "$OUT.novo/"; done # what 0.1.2 changes in the user's own weights
cp -- "$SRC/LICENSE" "$OUT.novo/LICENSE-DLSSNR-AMD"; glslc --target-env=vulkan1.2 -O -DF5_AMD=1 -I "$D/../model" "$D/../model/frame.comp" -o "$OUT.novo/frame.spv"; spirv-val --target-env vulkan1.2 "$OUT.novo/frame.spv"
rm -rf -- "$OUT"; mv -T -- "$OUT.novo" "$OUT"
