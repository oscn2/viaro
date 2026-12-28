#!/usr/bin/env python3
"""All signs of android/.../Drawings.kt on one SVG page: show_icons.py out.svg"""
import re, sys, os
s=open(os.path.join(os.path.dirname(__file__),"../android/app/src/main/java/app/viaro/Drawings.kt")).read(); s=s[:s.index("private val kinds")]
l=re.findall(r'"(\w+)" to "([^"]+)"',s); n=12; o=['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d"><rect width="100%%" height="100%%" fill="white"/>'%(n*100,(len(l)//n+1)*100)]
for i,(k,p) in enumerate(l):
    a,b=(p.split("|")+[""])[:2]; st='stroke="#1c2430" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" fill="none"'
    o.append('<g transform="translate(%d,%d) scale(2.7)"><path d="%s" %s/>%s</g><text x="%d" y="%d" font-size="13" font-family="sans-serif" text-anchor="middle">%s</text>'%(i%n*100+18,i//n*100+8,a,st,'<path d="%s" fill="#1c2430"/>'%b if b else "",i%n*100+50,i//n*100+90,k))
open(sys.argv[1],"w").write("\n".join(o)+"</svg>")
