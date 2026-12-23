"""Times orbiting a scene in the editor without a person at the screen.

Opens the scene, waits until frame <start_frame> (late enough for the shader build), orbits with Alt+middle drag
for 120 frames, lets go and lets the picture smooth. Prints the frame times while orbiting and while still.
Set ISOFORM_SNAPSHOT_SYNC=1 to wait for the GPU every frame, so each time is the real cost of that frame.

usage: python tools/measure_orbit.py <isoform.exe> <scene> <output prefix> [start_frame]
"""
import os, subprocess, sys, statistics
exe, scene, out = sys.argv[1], sys.argv[2], sys.argv[3]
start = int(sys.argv[4]) if len(sys.argv) > 4 else 400
orbit_frames = 120
cx, cy = 900, 600
events = [f"{start},{cx},{cy},0", f"{start+1},{cx},{cy},12"]
for i in range(orbit_frames):
    events.append(f"{start+2+i},{cx+3*(i+1)},{cy+1*(i+1)//2},12")
end = start + 2 + orbit_frames
events.append(f"{end},{cx+3*orbit_frames},{cy},0")
env = dict(os.environ)
env.update({
    "ISOFORM_SNAPSHOT": out + ".bmp",
    "ISOFORM_SNAPSHOT_SCENE": scene,
    "ISOFORM_SNAPSHOT_COMMANDS": "maximize",
    "ISOFORM_SNAPSHOT_FRAMES": str(end + 120),
    "ISOFORM_SNAPSHOT_FRAME_TIMES": out + ".txt",
    "ISOFORM_SNAPSHOT_INPUT": ";".join(events),
})
subprocess.run([exe], env=env, check=False, timeout=900)
times = [float(l) for l in open(out + ".txt") if l.strip()]
orbit = times[start + 5:end - 1]
still = times[end + 10:end + 26]
def summary(name, xs):
    if not xs:
        print(name, "none"); return
    xs2 = sorted(xs)
    print(f"{name}: n={len(xs)} median={statistics.median(xs):.1f} ms p90={xs2[int(0.9*(len(xs)-1))]:.1f} ms max={max(xs):.1f} ms -> {1000/statistics.median(xs):.1f} fps")
summary("orbit", orbit)
summary("still(accumulating)", still)
print("frames before orbit (last 5):", [round(x,1) for x in times[start-5:start]])
