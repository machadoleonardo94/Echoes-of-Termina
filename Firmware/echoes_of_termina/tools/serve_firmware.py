#!/usr/bin/env python3
"""Serve the generated releases/ folder with CORS, for testing "Check for updates".

The console is a page on http://echoes.local. When it fetches a manifest from a
different origin, the browser requires that origin to send
`Access-Control-Allow-Origin`. GitHub Pages / raw.githubusercontent.com do; a bare
`python -m http.server` does not. This is the bench version.

    python tools/collect_firmware.py
    python tools/serve_firmware.py
    # then put the printed URL in the console's "Update manifest" field

This is a development tool. It has no authentication and serves whatever is under
the directory; run it only on a trusted LAN.
"""

from __future__ import annotations

import argparse
import functools
import http.server
import socket
import sys
from pathlib import Path


class CorsHandler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self) -> None:
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Access-Control-Allow-Methods", "GET, HEAD, OPTIONS")
        self.send_header("Access-Control-Allow-Headers", "*")
        self.send_header("Access-Control-Max-Age", "600")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def do_OPTIONS(self) -> None:
        self.send_response(204)
        self.end_headers()

    def log_message(self, fmt: str, *args) -> None:
        sys.stderr.write("[firmware] %s %s\n" % (self.address_string(), fmt % args))


def lan_address() -> str:
    """Best-effort local address for the URL printed to the user (no traffic sent)."""
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        probe.connect(("8.8.8.8", 80))
        return probe.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        probe.close()


def default_directory() -> Path:
    root = Path(__file__).resolve().parent.parent
    # The release folder was renamed from firmware/ to releases/; serve whichever
    # the checkout actually has.
    if (root / "releases").is_dir():
        return root / "releases"
    return root / "firmware"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--directory", type=Path, default=None,
                        help="folder to serve (default: <project>/releases, or firmware/ if present)")
    parser.add_argument("--bind", default="0.0.0.0", help="address to bind (default: all interfaces)")
    parser.add_argument("--port", type=int, default=8099, help="port (default: 8099)")
    args = parser.parse_args()

    directory = (args.directory or default_directory()).resolve()
    if not directory.is_dir():
        raise SystemExit(f"Not a directory: {directory}\nRun tools/collect_firmware.py first.")

    handler = functools.partial(CorsHandler, directory=str(directory))
    server = http.server.ThreadingHTTPServer((args.bind, args.port), handler)

    host = lan_address()
    print(f"Serving {directory}")
    print(f"Manifest URL: http://{host}:{args.port}/latest.json")
    print("Put that in the console's Update manifest field. Ctrl+C to stop.")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
