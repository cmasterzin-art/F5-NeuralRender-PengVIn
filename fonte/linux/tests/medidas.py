import json,sys,os
D=os.path.expanduser('~/.local/share/PengVIn-F5/build/teste/medidas/')
for n in sys.argv[1:]:
    d=json.load(open(D+n+'.json')); s=d['statistics']; h=d['shown']
    print(f"{n:6} base {s['mean_fps']:.1f} fps median {s['median_frame_ms']:.1f} ms p99 {s['p99_frame_ms'] or 0:.1f} max {s['max_frame_ms']:.1f} | shown {h['mean_fps']:.1f} fps | vram {s['sampled_peak_vram_bytes']/2**30:.2f} GiB | lost {d['diagnosis']['reported_lost_events']}")
