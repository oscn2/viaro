#!/usr/bin/env python3
"""German must have every text, with the same placeholders."""
import os,re,sys
r=os.path.dirname(os.path.abspath(__file__))+"/../android/app/src/main/res/"
def load(d): return {k:v for k,t,v in re.findall(r'<string name="(\w+)"([^>]*)>(.*?)</string>',open(r+d+"/strings.xml").read(),re.S) if 'translatable="false"' not in t}
en=load("values"); bad=0
for d,whole in(("values-de",True),("values-es",False)):
    x=load(d); f=lambda s:sorted(re.findall(r"%(?:\d\$)?[\d.]*[a-z]",s))
    for k in en:
        if k not in x:
            if whole: print(d,"misses",k); bad=1
        elif f(en[k])!=f(x[k]): print(d,k,"placeholders differ"); bad=1
    for k in x:
        if k not in en: print(d,"has unknown",k); bad=1
# No emojis and no font symbols as icons: signs are drawn in Drawings.kt.
import re as _re, glob as _glob, os as _os
_bad=[(f,n) for f in _glob.glob(_os.path.join(_os.path.dirname(_os.path.abspath(__file__)),"../android/app/src/main/**/*.*"),recursive=True) if f.endswith((".kt",".xml")) for n,l in enumerate(open(f),1) if _re.search("[\u2190-\u2191\u2193-\u21ff\u2300-\u27bf\u2900-\u2bff\U0001f000-\U0001ffff]",l)]
if _bad: print("symbols in texts:",*_bad,sep="\n  "); bad=1
else: print("no emojis")
sys.exit(bad)
