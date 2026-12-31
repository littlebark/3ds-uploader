#!/usr/bin/env python3
"""Reference receiver for the 3DS Uploader homebrew app.

Accepts two body formats on POST /upload:

  1. Raw body (what the 3DS sends):  Content-Type: text/plain (or anything
     that is not multipart/*). The whole request body IS the file content.
     Optional header X-File-Name gives the original file name.
  2. multipart/form-data with a field named "file" (browser / curl -F).

Run:
    python receiver.py --port 8000
Files are written to ./received/.
"""
import argparse
import json
import os
import time
from email.parser import BytesParser
from email.policy import default as email_policy
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

SAVE_DIR = "received"


class Handler(BaseHTTPRequestHandler):
    server_version = "3ds-uploader-receiver/1.0"

    def _reply(self, code, payload):
        data = json.dumps(payload).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        if not self.path.startswith("/upload"):
            self._reply(404, {"ok": False, "error": "POST /upload only"})
            return

        length = int(self.headers.get("Content-Length") or 0)
        if length <= 0:
            self._reply(411, {"ok": False, "error": "Content-Length required"})
            return

        body = self.rfile.read(length)
        ctype = self.headers.get("Content-Type", "")
        name = None
        data = None

        if ctype.lower().startswith("multipart/form-data"):
            head = ("Content-Type: " + ctype + "\r\nMIME-Version: 1.0\r\n\r\n").encode("latin-1")
            msg = BytesParser(policy=email_policy).parsebytes(head + body)
            for part in msg.iter_parts():
                if part.get_param("name", header="content-disposition") == "file":
                    data = part.get_payload(decode=True)
                    name = part.get_filename()
                    break
            if data is None:
                self._reply(400, {"ok": False, "error": "multipart field 'file' not found"})
                return
        else:
            data = body
            name = self.headers.get("X-File-Name")

        name = os.path.basename(name or ("upload_%d.txt" % int(time.time())))
        os.makedirs(SAVE_DIR, exist_ok=True)
        out_path = os.path.join(SAVE_DIR, name)
        with open(out_path, "wb") as f:
            f.write(data)

        print("[%s] %s <- %s (%d bytes)" % (time.strftime("%H:%M:%S"), name,
                                             self.headers.get("Content-Type", "?"), len(data)),
              flush=True)
        self._reply(200, {"ok": True, "file": name, "bytes": len(data)})

    def log_message(self, fmt, *args):  # keep console output tidy
        print("[%s] %s" % (time.strftime("%H:%M:%S"), fmt % args), flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8000)
    ap.add_argument("--host", default="0.0.0.0")
    args = ap.parse_args()
    srv = ThreadingHTTPServer((args.host, args.port), Handler)
    print("Listening on http://%s:%d/upload -> %s/" % (args.host, args.port, os.path.abspath(SAVE_DIR)), flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
