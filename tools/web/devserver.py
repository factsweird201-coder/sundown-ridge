#!/usr/bin/env python3
"""Local test server for the browser build: serves web/dist and saves POST /shot images to build/webshots."""
import http.server, os, sys, itertools
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIST, SHOTS = os.path.join(ROOT, 'web', 'dist'), os.path.join(ROOT, 'build', 'webshots')
os.makedirs(SHOTS, exist_ok=True)
counter = itertools.count()
class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k): super().__init__(*a, directory=DIST, **k)
    def do_POST(self):
        n = int(self.headers.get('Content-Length', 0)); data = self.rfile.read(n)
        global counter
        if self.path.endswith('/shot'):
            open(os.path.join(SHOTS, f'shot_{next(counter):02d}.png'), 'wb').write(data)
        elif self.path.endswith('/tourstart'):   # a new tour replaces the previous shots
            for f in os.listdir(SHOTS):
                if f.startswith('shot_') and f.endswith('.png'): os.remove(os.path.join(SHOTS, f))
            counter = itertools.count()
        self.send_response(204); self.end_headers()
    def end_headers(self):
        self.send_header('Cache-Control', 'no-store'); super().end_headers()
    def log_message(self, *a): pass
http.server.ThreadingHTTPServer(('127.0.0.1', int(sys.argv[1]) if len(sys.argv) > 1 else 5196), H).serve_forever()
