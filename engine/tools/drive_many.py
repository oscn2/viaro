#!/usr/bin/env python3
"""Simulated drives (GPS noise, no GPS in tunnels) over random trips. drive_many.py REGION [count] [seed]; run from engine/"""
import subprocess,random,sys,collections,concurrent.futures as f
T=[(47.39,8.05),(46.95,7.44),(46.20,6.14),(47.56,7.59),(47.05,8.31),(46.85,9.53),(46.01,8.96),(46.23,7.36),(47.42,9.37),(47.00,6.93),(46.52,6.63),(46.69,7.87),(47.70,8.63),(46.50,9.84),(46.90,8.63),(46.32,7.98)]
r=random.Random(int(sys.argv[3]) if len(sys.argv)>3 else 5); jobs=[]
for _ in range(int(sys.argv[2]) if len(sys.argv)>2 else 60):
    a,b=r.sample(T,2); jobs.append([f"{x[0]+r.uniform(-.03,.03):.5f},{x[1]+r.uniform(-.04,.04):.5f}" for x in (a,b)])
def go(j): return j,subprocess.run(["build/viaro","guide",sys.argv[1],*j,"drive"],capture_output=True,text=True).stdout
bad=0; now=collections.Counter()
with f.ThreadPoolExecutor(8) as e:
    for j,o in e.map(go,jobs):
        l=o.splitlines(); x=[y for y in l if '!!' in y]; off=int(l[-1].split()[2]) if l and l[-1].startswith('off') else -1
        turns=int(l[0].split(',')[1].split()[0]); n=sum(' in    0 m' in y for y in l); now['turns']+=turns; now['now']+=n; now['spoken']+=sum(' m  in ' in y for y in l)
        now['off']+=max(off,0); now['failed']+=off<0
        if x or off:
            bad+=1
            if bad<6: print(j,'jumps',len(x),'off',off,x[:1])
print('drives',len(jobs),'with problems',bad,dict(now))
