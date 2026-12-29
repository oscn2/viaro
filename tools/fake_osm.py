#!/usr/bin/env python3
"""OpenStreetMap for tests of corrections: fake_osm.py PORT [ok|lost|conflict|refuse] LAT,LON. Takes the real surroundings of the place once (read only, kept in
engine/build) and keeps every change to itself. lost: the answer to an upload never comes; conflict: somebody else is always faster; refuse: 403.
In the debug build: settings key osmUrl = http://10.0.2.2:PORT"""
import base64,copy,hashlib,json,math,os,sys,time,urllib.request,xml.etree.ElementTree as X
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from urllib.parse import urlparse,parse_qs
mode=sys.argv[2]; la,lo=map(float,sys.argv[3].split(",")); f=f"engine/build/osm_{la}_{lo}.json"
if not os.path.exists(f):
    a=.0035; o=a/math.cos(math.radians(la)); r=urllib.request.Request(f"https://api.openstreetmap.org/api/0.6/map.json?bbox={lo-o:.6f},{la-a:.6f},{lo+o:.6f},{la+a:.6f}",headers={"User-Agent":"Viaro-dev"}); open(f,"wb").write(urllib.request.urlopen(r,timeout=60).read())
D={(e["type"],e["id"]):e for e in json.load(open(f))["elements"]}; sets={}; codes={}; made={}; diffs={}; boxes={}; state={"n":9000000000}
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
        if p.endswith("/map.json"): return s.out({"elements":[e for e in D.values() if e["type"]!="way" or all(("node",n) in D for n in e["nodes"])]})
        if s.headers.get("Authorization")!="Bearer T1": return s.out("no",401)
        if p.endswith("/user/details.json"): return s.out({"user":{"display_name":"Testerin"}})
        w=p.split("/api/0.6/")[1].split("/")
        if w[0]=="changesets.json": return s.out({"changesets":[{"id":k,"created_at":made[k][1],"changes_count":sets[k],"tags":made[k][0],**boxes.get(k,{})} for k in sorted(sets,reverse=True)]})
        if w[0] in("ways.json","nodes.json"):
            kind=w[0][:-6]; ids=[int(n) for n in q[w[0][:-5]].split(",")]; far=[n for n in ids if (kind,n) not in D and n<9e9]  # beyond the small piece kept here: from the real server, read only
            if far: r=urllib.request.Request(f"https://api.openstreetmap.org/api/0.6/{w[0]}?{w[0][:-5]}="+",".join(map(str,far)),headers={"User-Agent":"Viaro-dev"}); D.update({(e["type"],e["id"]):e for e in json.load(urllib.request.urlopen(r,timeout=30))["elements"]}); print("  fetched",len(far),flush=True)
            l=[D.get((kind,n)) for n in ids]; return s.out("gone",404) if None in l else s.out({"elements":[{**e,"version":e["version"]+(mode=="conflict")} for e in l]})
        if w[0]=="way" and w[-1]=="relations.json": return s.out({"elements":[e for (t,_),e in D.items() if t=="relation" and any(m["type"]=="way" and m["ref"]==int(w[1]) for m in e["members"])]})
        if w[0] in("way","node"):
            e=dict(D[w[0],int(w[1].split(".")[0])]); 
            if mode=="conflict": e["version"]+=1
            return s.out({"elements":[e]+[D["node",n] for n in set(e.get("nodes",[]))]})
        if w[1]=="create":
            t={x.get("k"):x.get("v") for x in X.fromstring(body).iter("tag")}; print("  ",t,flush=True); k=len(sets)+501; sets[k]=0; made[k]=(t,time.strftime("%Y-%m-%dT%H:%M:%SZ",time.gmtime()))
            return s.out("You are blocked, please read your messages.",403) if mode=="refuse" else s.out(str(k),kind="text/plain")
        k=int(w[1].split(".")[0])
        if len(w)==2: return s.out({"changeset":{"id":k,"changes_count":sets[k]}})
        if w[2]=="close": return s.out("")
        if w[2]=="download": return s.out("<osmChange>"+diffs.get(k,"")+"</osmChange>",kind="text/xml")
        print("  ",body[:700],flush=True)
        N=copy.deepcopy(D); new={}; out=[]; ref=lambda t,v: new[t,int(v)] if int(v)<0 else int(v); n=0  # all or nothing
        try:
            for act in X.fromstring(body):
                for e in act:
                    t={x.get("k"):x.get("v") for x in e.iter("tag")}; assert int(e.get("changeset"))==k; i=int(e.get("id")); n+=1
                    if act.tag=="create": assert i<0 and (e.tag,i) not in new; state["n"]+=1; new[e.tag,i]=state["n"]; o=N[e.tag,state["n"]]={"type":e.tag,"id":state["n"],"version":0}
                    else:
                        o=N[e.tag,i]
                        if o["version"]!=int(e.get("version")): return s.out("Version mismatch",409)
                    if t: o["tags"]=t
                    else: o.pop("tags",None)
                    o["version"]+=1; o["changeset"]=k
                    if e.tag=="node": o["lat"]=float(e.get("lat")); o["lon"]=float(e.get("lon")); out.append(o)
                    if e.tag=="way": o["nodes"]=[ref("node",x.get("ref")) for x in e.iter("nd")]; assert len(o["nodes"])>1 and all(("node",x) in N for x in o["nodes"]); out+=[N["node",x] for x in o["nodes"]]
                    if e.tag=="relation": o["members"]=[{"type":x.get("type"),"ref":ref(x.get("type"),x.get("ref")),"role":x.get("role")} for x in e.iter("member")]; assert o["members"]
                    diffs[k]=diffs.get(k,"")+f'<{act.tag}><{e.tag} id="{o["id"]}" changeset="{k}" version="{o["version"]}"/></{act.tag}>'
        except (AssertionError,KeyError) as x: print("  BAD",repr(x),flush=True); return s.out("Precondition failed",412)
        D.clear(); D.update(N); sets[k]+=n
        if out: boxes[k]={"min_lat":min(x["lat"] for x in out),"max_lat":max(x["lat"] for x in out),"min_lon":min(x["lon"] for x in out),"max_lon":max(x["lon"] for x in out)}
        print("  OK",n,"changes; ways",[(x["id"],x.get("tags",{}).get("maxspeed"),len(x["nodes"])) for x in N.values() if x["type"]=="way" and x.get("changeset")==k],"relations",sum(x["type"]=="relation" and x.get("changeset")==k for x in N.values()),flush=True)
        if mode=="lost" and state.setdefault("l",0)==0: state["l"]=1; s.close_connection=True; s.connection.close(); return
        s.out("<diffResult/>",kind="text/xml")
    do_GET=do_POST=do_PUT=do
    def log_message(s,*a): pass
ThreadingHTTPServer(("0.0.0.0",int(sys.argv[1])),H).serve_forever()
