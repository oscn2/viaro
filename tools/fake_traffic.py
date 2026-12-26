#!/usr/bin/env python3
"""Stands in for the Swiss traffic service: fake_traffic.py FIRST.xml [PORT]. Key "test" is accepted. Put further messages into
FIRST.xml.next to have them sent once, as the real service does for changes. Logs one line per request."""
import http.server, os, sys
first=sys.argv[1]
class H(http.server.BaseHTTPRequestHandler):
    def do_POST(s):
        body=s.rfile.read(int(s.headers.get("Content-Length",0))); since=s.headers.get("If-Modified-Since"); code,data=200,b""
        if s.headers.get("Authorization")!="Bearer test": code=401
        elif not since: data=open(first,"rb").read()
        elif os.path.exists(first+".next"): data=open(first+".next","rb").read(); os.rename(first+".next",first+".sent")
        else: code=304
        ok=b"d2LogicalModel" in body and "pullTrafficMessages" in s.headers.get("SOAPAction","")
        print(code,"since",since,"body ok" if ok else "BODY WRONG",len(data),flush=True); s.send_response(code); s.send_header("Content-Length",str(len(data))); s.end_headers(); s.wfile.write(data)
    def log_message(s,*a): pass
http.server.ThreadingHTTPServer(("127.0.0.1",int(sys.argv[2]) if len(sys.argv)>2 else 8099),H).serve_forever()
