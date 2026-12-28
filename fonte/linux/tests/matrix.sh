#!/usr/bin/env bash
# One run per F5 option on the card, one after another (never two at once); stops at the first sign of a GPU fault.
L=$(dirname "$(dirname "$(realpath "$0")")"); D=$1; I=$2; O=$D/matrix.txt; : > "$O"
run(){ n=$1; w=$2; shift 2; F5_HOME= "$L/gpu.sh" "$D" "m_$n" "$I" 26 "$w" "$@" | grep "^==\|rror" >> "$O"; grep -q "DEVICE_LOST\|= -4" "$D/m_$n.log" && { echo "STOP: device lost at $n" >> "$O"; exit 1; }; }
E=Enabled=true
run base after $E; run scale50 after $E WorkingScale=0.5; run scale150 after $E WorkingScale=1.5; run edges after $E SpatialCompression=true
run reuse after $E DetailReuse=true DetailReuseMinFps=0; run flatten after $E InputFlatten=1 InputFlattenStrength=1; run hint after $E InputStructureHint=true; run style2 after $E Style=2
run lut after $E LutFile=AgX-Blender-Punchy.cube; run post after $E PostLutFile1=AgX-Blender-Punchy.cube PostLutEnabled1=true PostLutStackEnabled=true; run contrast after $E PostLutContrast=0.5 PostLutStackEnabled=true
run skin after $E SkinProtection=true SkinToneEnabled=true ShowSkinMask=true; run scatter after $E SkinScatter=true; run fade after $E DepthFade=true DepthFadeFarStrength=0; run region after $E RegionLookMode=1
run superior after $E Transfer=2 WorkingScale=0.5; run compare after $E Compare=1; run cut after $E SceneCut=2; run rev1 after $E ReversibleMode=1; run rev2 after $E ReversibleMode=2; run int0 after $E Intensity=0; run apply0 after $E ApplyModel=false; run debug after $E DebugView=1
U="$E Precision=4 Transfer=11 WhitePointSource=3 SkinMaskSource=1 SkinMaskStability=0 ReversibleMode=4 Intensity=2 LocalStructure=2 LocalTone=2 SkinStructure=2"
run before1 before $U RunBeforeSR=true Passes=1; run before2 before $U RunBeforeSR=true Passes=2 Pass2Style=2
run final finished $E FinishedPicture=true; run final2 finished $U FinishedPicture=true Passes=2 WorkingScale=0.67; run final_lut finished $E FinishedPicture=true PostLutFile1=AgX-Blender-Punchy.cube PostLutEnabled1=true PostLutStackEnabled=true
echo done >> "$O"
