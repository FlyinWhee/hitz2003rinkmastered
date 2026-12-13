import http.server,sys,os
os.chdir(sys.argv[1])
class H(http.server.SimpleHTTPRequestHandler):
    def do_PUT(self):
        n=int(self.headers['Content-Length']); d=self.rfile.read(n)
        open('out.webm','wb').write(d); print('GOT',len(d),self.path,flush=True)
        self.send_response(200); self.end_headers()
    def log_message(self,*a): pass
http.server.ThreadingHTTPServer(('127.0.0.1',8731),H).serve_forever()
