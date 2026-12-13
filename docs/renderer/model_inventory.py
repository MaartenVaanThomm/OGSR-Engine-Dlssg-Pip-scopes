"""Audit model labels in a fixed non-overlapping set of renderer commit ranges."""
import collections
import re
import subprocess
import sys

def commits(start, end):
    return subprocess.check_output(["git","log","--first-parent","--no-merges","--format=%cI%n%B%x00",start+".."+end],encoding="utf-8",errors="replace").strip().split("\0")[:-1]

def report(end):
    start="d023920df"
    for name,stop in [("Prior research and Phase 1","e56c53247"),("2","712683f1d"),("3","8e14ed2e6"),("4 and early 4B","9e72afdcb"),("4B and instrumentation",end)]:
        counts=collections.Counter()
        times=[]
        for entry in commits(start,stop):
            stamp,body=entry.strip().split("\n",1)
            times.append(stamp)
            labels=" ".join(re.findall(r"(?im)^(?:ai-model|model|co-authored-by): *(.*)$",body)).lower()
            found=[key for key in ["astra","terra","muse","opus","neon"] if key in labels]
            counts[found[0] if len(found)==1 else "mixed" if found else "other"]+=1
        print(name, start, stop,len(times),dict(counts),min(times),max(times))
        start=stop

if __name__=="__main__":
    report(sys.argv[1])
