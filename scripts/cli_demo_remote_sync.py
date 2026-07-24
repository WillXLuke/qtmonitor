#!/usr/bin/env python3
"""CLI demo receiver for QtMonitor remote sync JSON data.

Usage:
    python3 cli_demo.py

It listens on http://0.0.0.0:8000/ingest and prints received JSON payloads to stdout.
"""
import json
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        if self.path != "/ingest":
            self.send_response(404)
            self.end_headers()
            return

        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length).decode("utf-8", errors="replace")
        try:
            data = json.loads(body)
        except json.JSONDecodeError:
            data = {"raw": body}

        print(f"[{data.get('timestamp', '?')}] hostname={data.get('hostname', '?')} "
              f"interval_ms={data.get('interval_ms', '?')}")
        for item in data.get("data", []):
            print(f"  {item.get('sensor', '?'):50s} {item.get('value', 0):8.2f} {item.get('unit', '')}")
        print()
        sys.stdout.flush()

        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(b'{"status":"ok"}')

    def log_message(self, format, *args):
        pass


if __name__ == "__main__":
    server = HTTPServer(("0.0.0.0", 8000), Handler)
    print("QtMonitor CLI demo receiver listening on http://0.0.0.0:8000/ingest")
    print("Press Ctrl+C to stop\n")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped.")
