#!/usr/bin/env python3
"""QtMonitor remote sync test tool.

Runs either as a receiver (to catch data sent by QtMonitor's RemoteSyncManager)
or as a sender (to push fake sensor data into QtMonitor's RemoteCollector).

Examples:
    # Receive data from a QtMonitor instance on port 8000
    python3 scripts/test_remote_sync.py receive

    # Send fake data to a QtMonitor collector every second
    python3 scripts/test_remote_sync.py send --url http://127.0.0.1:8000/ingest
"""
import argparse
import json
import random
import socket
import sys
import time
import uuid
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, HTTPServer
from ipaddress import ip_address, ip_network
from urllib.parse import urlparse


def _color(code: str, text: str) -> str:
    return f"\033[{code}m{text}\033[0m" if sys.stdout.isatty() else text


def _now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%f")[:-3] + "Z"


# ---------------------------------------------------------------------------
# Receiver
# ---------------------------------------------------------------------------
class ReceiverHandler(BaseHTTPRequestHandler):
    allowlist = []  # list of ip_network or single ip_address

    def _send_json(self, code: int, body: bytes):
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def _client_allowed(self) -> bool:
        if not self.allowlist:
            return True
        client = ip_address(self.client_address[0])
        for net in self.allowlist:
            if isinstance(net, ip_network) and client in net:
                return True
            if isinstance(net, ip_address) and client == net:
                return True
        return False

    def do_POST(self):
        if not self._client_allowed():
            self._send_json(403, b'{"status":"forbidden"}')
            return

        if not self.path.startswith("/ingest"):
            self._send_json(404, b'{"status":"not found"}')
            return

        length = int(self.headers.get("Content-Length", 0))
        raw = self.rfile.read(length).decode("utf-8", errors="replace")
        try:
            data = json.loads(raw)
        except json.JSONDecodeError:
            self._send_json(400, b'{"status":"bad json"}')
            return

        self._print_payload(data)
        self._send_json(200, b'{"status":"ok"}')

    def _print_payload(self, data: dict):
        ts = data.get("timestamp", "?")
        host = data.get("hostname", "?")
        interval = data.get("interval_ms", "?")
        print(_color("1;36", f"[{ts}]"), end=" ")
        print(f"from={_color('1;33', host)} interval_ms={interval}")
        for item in data.get("data", []):
            sensor = item.get("sensor", "?")
            value = item.get("value", 0.0)
            unit = item.get("unit", "")
            t = item.get("time", 0.0)
            print(f"  {_color('1;32', sensor):40s} "
                  f"{_color('1;35', f'{value:8.2f}'):>10s} {_color('0;34', unit)} "
                  f"(t={t:.3f}s)")
        sys.stdout.flush()

    def log_message(self, format, *args):
        pass


def run_receive(args):
    ReceiverHandler.allowlist = list(_parse_allowlist(args.allowlist)) if args.allowlist else []
    server = HTTPServer((args.host, args.port), ReceiverHandler)
    print(_color("1;32", f"Receiver listening on http://{args.host}:{args.port}/ingest"))
    if ReceiverHandler.allowlist:
        nets = ", ".join(str(n) for n in ReceiverHandler.allowlist)
        print(_color("0;33", f"Allowlist: {nets}"))
    print(_color("0;30", "Press Ctrl+C to stop\n"))
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped.")
        server.shutdown()


# ---------------------------------------------------------------------------
# Sender
# ---------------------------------------------------------------------------
def _fake_sensors() -> list:
    """Return a deterministic set of fake sensor names."""
    return [
        "coretemp-isa-0000/Core 0",
        "coretemp-isa-0000/Core 1",
        "coretemp-isa-0000/Core 2",
        "coretemp-isa-0000/Core 3",
        "nvme-pci-0100/Composite",
        "acpitz-acpi-0/temp1",
    ]


def _build_payload(hostname: str, sensors: list, unit: str, elapsed: float) -> dict:
    data = []
    base = 35.0 if unit == "°C" else 95.0
    for name in sensors:
        # Slightly wander each value so the chart looks alive.
        value = base + random.uniform(-5.0, 15.0) + (hash(name) % 7) * 0.5
        if unit == "°F":
            value = value * 1.8 + 32.0
        data.append({
            "sensor": name,
            "value": round(value, 2),
            "unit": unit,
            "time": round(elapsed, 3),
            "hostname": hostname,
        })
    return {
        "timestamp": datetime.now(timezone.utc).isoformat(),
        "hostname": hostname,
        "interval_ms": 1000,
        "data": data,
    }


def _send_one(url: str, payload: dict, verbose: bool) -> bool:
    parsed = urlparse(url)
    host = parsed.hostname or "127.0.0.1"
    port = parsed.port or 80
    path = parsed.path or "/ingest"
    body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
    headers = [
        f"POST {path} HTTP/1.1",
        f"Host: {host}",
        f"Content-Type: application/json",
        f"Content-Length: {len(body)}",
        "Connection: close",
        "",
        "",
    ]
    request = "\r\n".join(headers).encode("utf-8") + body

    try:
        with socket.create_connection((host, port), timeout=5.0) as sock:
            sock.sendall(request)
            response = b""
            while True:
                chunk = sock.recv(4096)
                if not chunk:
                    break
                response += chunk
        if verbose:
            print(_color("0;30", response.decode("utf-8", errors="replace").strip()))
        return b"200" in response.splitlines()[0] if response else False
    except Exception as e:
        print(_color("1;31", f"Send failed: {e}"))
        return False


def run_send(args):
    sensors = args.sensors or _fake_sensors()
    hostname = args.hostname or f"test-{uuid.uuid4().hex[:8]}"
    unit = args.unit
    elapsed = 0.0
    print(_color("1;32", f"Sending to {args.url} every {args.interval}ms"))
    print(_color("0;33", f"hostname={hostname} unit={unit} sensors={len(sensors)}"))
    try:
        while True:
            payload = _build_payload(hostname, sensors, unit, elapsed)
            ok = _send_one(args.url, payload, args.verbose)
            if ok:
                print(_color("1;32", f"[{_now()}]"), end=" ")
                print(f"sent {len(sensors)} readings")
            else:
                print(_color("1;31", f"[{_now()}]"), end=" ")
                print("send failed")
            time.sleep(args.interval / 1000.0)
            elapsed += args.interval / 1000.0
    except KeyboardInterrupt:
        print("\nStopped.")


# ---------------------------------------------------------------------------
# Utilities
# ---------------------------------------------------------------------------
def _parse_allowlist(text: str):
    for part in text.split(","):
        part = part.strip()
        if not part:
            continue
        if "/" in part:
            yield ip_network(part, strict=False)
        else:
            yield ip_address(part)


def main():
    parser = argparse.ArgumentParser(
        description="Test QtMonitor remote sync via command line.")
    sub = parser.add_subparsers(dest="command", required=True)

    recv = sub.add_parser("receive", help="Run an HTTP receiver for QtMonitor data.")
    recv.add_argument("--host", default="0.0.0.0", help="Bind address (default: 0.0.0.0)")
    recv.add_argument("--port", type=int, default=8000, help="Listen port (default: 8000)")
    recv.add_argument("--allowlist", default="", help="Comma-separated IPs/CIDRs allowed (default: all)")

    send = sub.add_parser("send", help="Send fake sensor data to a QtMonitor collector.")
    send.add_argument("--url", default="http://127.0.0.1:8000/ingest", help="Target collector URL")
    send.add_argument("--interval", type=int, default=1000, help="Send interval in ms (default: 1000)")
    send.add_argument("--hostname", default="", help="Sender hostname")
    send.add_argument("--unit", default="°C", choices=["°C", "°F", "C", "F"], help="Temperature unit")
    send.add_argument("--sensors", nargs="+", help="Sensor names to send")
    send.add_argument("--verbose", action="store_true", help="Print raw HTTP response")

    args = parser.parse_args()
    if args.command == "receive":
        run_receive(args)
    elif args.command == "send":
        run_send(args)


if __name__ == "__main__":
    main()
