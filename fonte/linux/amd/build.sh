#!/usr/bin/env bash
# build.sh <DLSSNR-AMD's source at 94190508 with PengVIn's rdna3.patch> <out = ../../f5/neural/amd> [sets = kept between runs]: F5's own AMD network. A copy
# of the source gets F5's changes; out: a library for each generation, every kernel once (spv/), `sets` (which file goes where) and frame.spv.
set -e; D=$(dirname "$(realpath "$0")"); SRC=$(realpath "$1"); OUT=$(realpath -m "${2:-$D/../../f5/neural/amd}"); W=$(mktemp -d); trap 'rm -rf -- "$W"' EXIT; SETS=$(realpath -m "${3:-$W/sets}")
cp -r --reflink=auto -- "$SRC" "$W/nr"; cd "$W/nr"; patch -p1 --fuzz=0 -s < "$D/pipelines-em-paralelo.patch"; python3 "$D/aplicar.py" .; cp "$D"/f5_net.{cpp,h} linux/src/core/
one() { a=$1 n=$2; s=linux/build/build_network.py; [ "$a" = 4 ] || s=windows/build/build_aco_network.py; python3 -I $s rdna$a ${n:+--network $n} --out "$SETS/rdna$a/${n:-base}" > "$W/$a-$n.log" 2>&1 || { tail -5 "$W/$a-$n.log"; exit 255; }; }; export -f one; export SETS W
if [ ! -e "$SETS/rdna4/base/temporal" ]; then mkdir -p "$SETS"/rdna{3,4}; for a in 3 4; do for n in "" CC_SMALL_FP8_OPTIMIZED CC_SMALL_FP8_OPTIMIZED-performance CC_SILVER_AARDWOLD_OPTIMIZED; do echo "$a $n"; done; done | xargs -P 4 -I{} bash -ec 'one {}'; fi
set --; source linux/build/arch/rdna4.sh; rm -rf -- "$OUT.novo"; mkdir -p "$OUT.novo/spv"
F=("${NR_PRODUCT_DEFINES[@]}" -std=c++17 -O2 -w -DNDEBUG -DNR_NO_MAIN=1 -DNR_INT4=1 -Ilinux/src/core -fPIC -fvisibility=hidden -ffile-prefix-map="$W/nr"=. $F5_AMD_FLAGS); jobs=()
for a in 3 4; do for f in f5_net nr_native_plan; do g++ "${F[@]}" $([ $a = 4 ] || echo -DNR_ARCH_RDNA3=1) -c linux/src/core/$f.cpp -o "$W/$a-$f.o" & jobs+=($!); done; done; for j in "${jobs[@]}"; do wait $j; done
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
cp -- "$SRC/LICENSE" "$OUT.novo/LICENSE-DLSSNR-AMD"; glslc --target-env=vulkan1.2 -O -I "$D/../model" "$D/../model/frame.comp" -o "$OUT.novo/frame.spv"; spirv-val --target-env vulkan1.2 "$OUT.novo/frame.spv"
rm -rf -- "$OUT"; mv -T -- "$OUT.novo" "$OUT"
