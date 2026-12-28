"""Runs the night's render jobs one after the other. Never before 23:30, and only while no one else uses the GPU.
usage: queue.py <log> <job file>; a job file holds one JSON list per line: [name, program, arg, ...]"""
import datetime as dt, json, subprocess, sys, time
START=dt.datetime(2026,12,28,23,30)
def others():
    # programs that draw; the desktop's own ones sit at a few percent and are not listed as compute-heavy
    out=subprocess.run(["powershell","-NoProfile","-Command","Get-Process | ? { $_.Name -match '^(isoform_cli|Isoform|new|before|gpu_check|blender)$' } | % { \"$($_.Id) $($_.Path)\" }"],capture_output=True,text=True).stdout
    return [l for l in out.splitlines() if l.strip()]
def load(): return int(subprocess.run(["nvidia-smi","--query-gpu=utilization.gpu","--format=csv,noheader,nounits"],capture_output=True,text=True).stdout.split()[0])
log=open(sys.argv[1],"a",buffering=1)
def say(*a): t=dt.datetime.now().strftime("%H:%M:%S"); print(t,*a,flush=True); print(t,*a,file=log)
for line in open(sys.argv[2]):
    if not line.strip(): continue
    name,*cmd=json.loads(line)
    while dt.datetime.now()<START: time.sleep(20)
    quiet=0; told=False
    while quiet<2:
        o=others(); busy=bool(o) or load()>25
        quiet=0 if busy else quiet+1
        if busy and not told: say("waiting, card in use by",o or "another program"); told=True
        time.sleep(2)
    t=time.time(); r=subprocess.run(cmd,capture_output=True,text=True,cwd="D:/worktrees/isoform-nautilus")
    say(name,"exit",r.returncode,f"{time.time()-t:.1f}s",(r.stdout+r.stderr).strip()[-400:])
    if "reset" in (r.stdout+r.stderr): say("driver reset, stopping"); sys.exit(1)
    time.sleep(5)
