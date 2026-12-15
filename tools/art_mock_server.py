#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A stand-in artwork provider for tests: answers the way real providers do, and badly.
Usage: art_mock_server.py PORT [TLSPORT CERT KEY]. GET /count returns request counts per first path part."""
import json, os, ssl, struct, sys, threading, time, zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

def png(w=64, h=48, seed=1):
    rows = b"".join(b"\x00" + b"".join(bytes(((x * seed + y * 3) & 255, (x + y * seed) & 255, (x * y + seed) & 255, 255))
                                       for x in range(w)) for y in range(h))
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")

GOOD = png()
counts = {}
lock = threading.Lock()

class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass
    def send(self, code, body=b"", ctype="image/png", extra=()):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        for k, v in extra: self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)
    def do_GET(self):
        parts = self.path.split("?")[0].lstrip("/").split("/")
        what = parts[0]
        if what == "count":
            with lock: return self.send(200, json.dumps(counts).encode(), "application/json")
        with lock: counts[what] = counts.get(what, 0) + 1
        if what == "ok": return self.send(200, GOOD)
        if what == "link":      # libretro-thumbnails: a duplicate is a symlink; the raw server sends the target path
            if parts[-1].startswith("Real"): return self.send(200, GOOD)
            return self.send(200, b"Real " + parts[-1].encode() + b"\n", "text/plain")
        if what == "missing": return self.send(404, b"Not Found", "text/plain")
        if what == "e500": return self.send(500, b"oops", "text/plain")
        if what == "e403": return self.send(403, b"blocked", "text/plain")
        if what == "limited": return self.send(429, b"slow down", "text/plain", [("Retry-After", "60")])
        if what == "html": return self.send(200, b"<html><body>Please enable JavaScript</body></html>", "text/html")
        if what == "truncated": return self.send(200, GOOD[: len(GOOD) // 2])
        if what == "slow":
            time.sleep(3)
            return self.send(200, GOOD)
        if what == "redirect": return self.send(302, b"", "text/plain", [("Location", "/ok/" + "/".join(parts[1:]))])
        if what == "dat": return self.send(200, b'clrmamepro ( name "x" )\ngame (\n name "Foo (USA)"\n rom ( name "a" size 1 crc 0000ABCD )\n)\n', "text/plain")
        self.send(404, b"?", "text/plain")

def main():
    port = int(sys.argv[1])
    servers = [ThreadingHTTPServer(("127.0.0.1", port), H)]
    if len(sys.argv) >= 5:
        s = ThreadingHTTPServer(("127.0.0.1", int(sys.argv[2])), H)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(sys.argv[3], sys.argv[4])
        s.socket = ctx.wrap_socket(s.socket, server_side=True)
        servers.append(s)
    for s in servers[1:]:
        threading.Thread(target=s.serve_forever, daemon=True).start()
    servers[0].serve_forever()

if __name__ == "__main__":
    main()
