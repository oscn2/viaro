#!/usr/bin/env python3
"""Timetable for tests: fake_transit.py PORT MODE, MODE = late | off | error | empty | broken: two rides Bern - Olten - Luzern, leaving in 10 minutes.
MODE = miss | change | track: a train every 15 minutes; miss: the first leaves in FIRST seconds (default 100); change: from the second question on
the first train is 12 minutes late, so that the change fails; track: from the second question on it leaves from platform 7 instead of 4.
In the debug build: settings key transitUrl = http://10.0.2.2:PORT"""
import json, sys, time
from http.server import BaseHTTPRequestHandler, HTTPServer
mode=sys.argv[2]; T0=int(time.time())//60*60+600
S={"Bern":(46.948831,7.439129),"Olten":(47.351935,7.9077),"Luzern":(47.050176,8.31018)}
def stop(n,t,late,pl,new,dep):
    k="departure" if dep else "arrival"; o={"station":{"id":"1","name":n,"coordinate":{"x":S[n][0],"y":S[n][1]}},"arrival":None,"arrivalTimestamp":None,"departure":None,"departureTimestamp":None,"delay":late,"platform":pl,"prognosis":{"platform":new}}
    o[k+"Timestamp"]=t; return o
def ch(late): return {"connections":[{"sections":[
  {"journey":{"category":"IC","number":"6","to":"Basel SBB","passList":[]},"walk":None,"departure":stop("Bern",T0,late,"4","7" if late else None,True),"arrival":stop("Olten",T0+1620,late,"8",None,False)},
  {"journey":{"category":"S","number":"8","to":"Luzern","passList":[]},"walk":None,"departure":stop("Olten",T0+1980,0,"11",None,True),"arrival":stop("Luzern",T0+4800,0,"3",None,False)}]}]}
I={"Bern":"8507000","Olten":"8500218","Luzern":"8505000"}
FIRST=int(sys.argv[3]) if len(sys.argv)>3 else 100
def near(q,k):
    a,b=map(float,q[k][0].split(",")); return min(S,key=lambda n:(S[n][0]-a)**2+(S[n][1]-b)**2)
def day(q,asked):
    import calendar,datetime,zoneinfo
    t=datetime.datetime.strptime(q["date"][0]+" "+q["time"][0],"%Y-%m-%d %H:%M").replace(tzinfo=zoneinfo.ZoneInfo("Europe/Zurich")).timestamp(); a=near(q,"from"); out=[]
    base=START+FIRST
    for k in range(40):
        d=base+k*900; late=12 if mode=="change" and k==0 and asked>1 else 0; new="7" if mode=="track" and k==0 and asked>1 else None
        def st(n,tt,l,pl,nw,dep): o=stop(n,int(tt),l,pl,nw,dep); o["station"]["id"]=I[n]; return o
        r1={"journey":{"category":"IC","number":str(60+k),"to":"Basel SBB","passList":[]},"walk":None,"departure":st("Bern",d,late,"4",new,True),"arrival":st("Olten",d+1620,late,"8",None,False)}
        r2={"journey":{"category":"S","number":str(80+k),"to":"Luzern","passList":[]},"walk":None,"departure":st("Olten",d+1980,0,"11",None,True),"arrival":st("Luzern",d+4800,0,"3",None,False)}
        l=[r1,r2] if a=="Bern" else [r2]
        if (d if a=="Bern" else d+1980)>=t-59: out.append({"sections":l})
    return {"connections":out[:4]}
START=int(time.time())
def iso(t): return time.strftime("%Y-%m-%dT%H:%M:%SZ",time.gmtime(t))
def world(): 
    p=lambda n,**k: {"name":n,"lat":S[n][0],"lon":S[n][1],**k}
    return {"itineraries":[{"legs":[{"mode":"BUS","displayName":"9","headsign":"Luzern","from":p("Bern"),"to":p("Luzern"),"startTime":iso(T0+300),"endTime":iso(T0+4000),"scheduledStartTime":iso(T0),"scheduledEndTime":iso(T0+3700),"cancelled":True}]}]}
class H(BaseHTTPRequestHandler):
    n=0
    def do_GET(s):
        H.n+=1; swiss="/v1/" in s.path; print(s.path[:60],flush=True)
        if mode=="error": s.send_response(503); s.end_headers(); return
        if mode in("miss","change","track"):
            from urllib.parse import urlparse,parse_qs
            q=parse_qs(urlparse(s.path).query); print("ask",near(q,"from") if swiss else "-",q.get("time"),flush=True)
            b=json.dumps(day(q,H.n) if swiss else {"itineraries":[]}).encode(); s.send_response(200); s.send_header("Content-Length",str(len(b))); s.end_headers(); s.wfile.write(b); return
        b=b"<html>oops" if mode=="broken" else json.dumps({"connections":[],"itineraries":[]} if mode=="empty" or (mode=="off" and swiss) else ch(0 if H.n<2 else 9) if swiss else world()).encode()
        s.send_response(200); s.send_header("Content-Length",str(len(b))); s.end_headers(); s.wfile.write(b)
    def log_message(s,*a): pass
HTTPServer(("0.0.0.0",int(sys.argv[1])),H).serve_forever()
