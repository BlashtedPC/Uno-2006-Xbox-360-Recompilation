"""Conservative memory-aware Ninja parallelism for local UNO compilation."""
import os
from pathlib import Path

GIB=1024**3

def choose_jobs(cpu, memory_bytes):
    """Aim for 1.75 GiB per job plus 2 GiB spare; never exceed visible CPUs."""
    cpu=max(1,int(cpu))
    if memory_bytes is None:
        return max(1,min(cpu,4))
    budget=max(0,memory_bytes-2*GIB)
    return max(1,min(cpu,32,budget//(7*GIB//4)))

def observed_resources(proc=Path('/proc'), cgroup=Path('/sys/fs/cgroup')):
    try: cpu=len(os.sched_getaffinity(0))
    except (AttributeError,OSError): cpu=os.cpu_count() or 2
    available=None
    try:
        for row in (proc/'meminfo').read_text().splitlines():
            if row.startswith('MemAvailable:'):
                available=int(row.split()[1])*1024; break
    except (OSError,ValueError,IndexError): pass
    # On common cgroup v2 systems use the effective path and its ancestors.
    try:
        paths=[]
        for line in (proc/'self/cgroup').read_text().splitlines():
            if line.startswith('0::/'):
                rel=Path(line[4:])
                if not rel.is_absolute() and '..' not in rel.parts:
                    root=cgroup.resolve(); node=(root/rel).resolve()
                    if node==root or root in node.parents: paths=[node,*[p for p in node.parents if p==root or root in p.parents]]
                break
        if not paths: paths=[cgroup]
        for p in paths:
            try:
                limit=(p/'memory.max').read_text().strip(); usage=int((p/'memory.current').read_text().strip())
                if limit!='max':
                    remain=max(0,int(limit)-usage); available=remain if available is None else min(available,remain)
            except (OSError,ValueError): pass
            try:
                quota,period=(p/'cpu.max').read_text().split()
                if quota!='max' and int(period)>0: cpu=min(cpu,max(1,(int(quota)+int(period)-1)//int(period)))
            except (OSError,ValueError): pass
    except OSError: pass
    return cpu,available

def build_jobs():
    return choose_jobs(*observed_resources())
