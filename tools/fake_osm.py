#!/usr/bin/env python3
"""OpenStreetMap for tests of corrections: fake_osm.py PORT [ok|lost|conflict|refuse] LAT,LON. Takes the real surroundings of the place once (read only, kept in
engine/build) and keeps every change to itself. lost: the answer to an upload never comes; conflict: somebody else is always faster; refuse: 403.
In the debug build: settings key osmUrl = http://10.0.2.2:PORT"""
import base64,hashlib,json,math,os,sys,urllib.request,xml.etree.ElementTree as X
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from urllib.parse import urlparse,parse_qs
mode=sys.argv[2]; la,lo=map(float,sys.argv[3].split(",")); f=f"engine/build/osm_{la}_{lo}.json"
if not os.path.exists(f):
    a=.0035; o=a/math.cos(math.radians(la)); r=urllib.request.Request(f"https://api.openstreetmap.org/api/0.6/map.json?bbox={lo-o:.6f},{la-a:.6f},{lo+o:.6f},{la+a:.6f}",headers={"User-Agent":"Viaro-dev"}); open(f,"wb").write(urllib.request.urlopen(r,timeout=60).read())
D={(e["type"],e["id"]):e for e in json.load(open(f))["elements"]}; sets={}; codes={}; state={"n":9000000000}
class H(BaseHTTPRequestHandler):
    protocol_version="HTTP/1.1"
    def out(s,b,code=200,kind="application/json"):
        b=b if isinstance(b,bytes) else (b if isinstance(b,str) else json.dumps(b)).encode(); s.send_response(code); s.send_header("Content-Type",kind); s.send_header("Content-Length",str(len(b))); s.end_headers(); s.wfile.write(b)
    def do(s):
        u=urlparse(s.path); q={k:v[0] for k,v in parse_qs(u.query).items()}; body=s.rfile.read(int(s.headers.get("Content-Length") or 0)).decode(); p=u.path; print(s.command,p,flush=True)
        if p=="/oauth2/authorize":
            assert q["code_challenge_method"]=="S256" and q["redirect_uri"]=="app.viaro:/osm" and q["scope"]=="read_prefs write_api"; codes["c1"]=q["code_challenge"]
            return s.out(f'<h1><a href="app.viaro:/osm?code=c1&state={q["state"]}">Authorize</a></h1>',kind="text/html")
        if p=="/oauth2/token":
            b={k:v[0] for k,v in parse_qs(body).items()}; good=codes.pop(b["code"],"")==base64.urlsafe_b64encode(hashlib.sha256(b["code_verifier"].encode()).digest()).decode().rstrip("="); print("  pkce",good,flush=True)
            return s.out({"access_token":"T1","token_type":"Bearer"} if good else {"error":"invalid_grant"},200 if good else 400)
        if p=="/oauth2/revoke": print("  ",body,flush=True); return s.out({})
        if p.endswith("/map.json"): return s.out({"elements":list(D.values())})
        if s.headers.get("Authorization")!="Bearer T1": return s.out("no",401)
        if p.endswith("/user/details.json"): return s.out({"user":{"display_name":"Testerin"}})
        w=p.split("/api/0.6/")[1].split("/")
        if w[0] in("way","node"):
            e=dict(D[w[0],int(w[1].split(".")[0])]); 
            if mode=="conflict": e["version"]+=1
            return s.out({"elements":[e]+[D["node",n] for n in set(e.get("nodes",[]))]})
        if w[1]=="create":
            t={x.get("k"):x.get("v") for x in X.fromstring(body).iter("tag")}; print("  ",t,flush=True); k=len(sets)+501; sets[k]=0
            return s.out("You are blocked, please read your messages.",403) if mode=="refuse" else s.out(str(k),kind="text/plain")
        k=int(w[1].split(".")[0])
        if len(w)==2: return s.out({"changeset":{"id":k,"changes_count":sets[k]}})
        if w[2]=="close": return s.out("")
        print("  ",body[:1500],flush=True)
        for act in X.fromstring(body):
            for e in act:
                t={x.get("k"):x.get("v") for x in e.iter("tag")}; assert int(e.get("changeset"))==k
                if act.tag=="create": state["n"]+=1; n={"type":"node","id":state["n"],"lat":float(e.get("lat")),"lon":float(e.get("lon")),"version":1,"tags":t}; D["node",n["id"]]=n
                else:
                    n=D[e.tag,int(e.get("id"))]
                    if n["version"]!=int(e.get("version")): return s.out("Version mismatch",409)
                    assert [int(x.get("ref")) for x in e.iter("nd")]==n.get("nodes",[]); n["tags"]=t; n["version"]+=1
                sets[k]+=1
        if mode=="lost" and state.setdefault("l",0)==0: state["l"]=1; s.close_connection=True; s.connection.close(); return
        s.out("<diffResult/>",kind="text/xml")
    do_GET=do_POST=do_PUT=do
    def log_message(s,*a): pass
ThreadingHTTPServer(("0.0.0.0",int(sys.argv[1])),H).serve_forever()
