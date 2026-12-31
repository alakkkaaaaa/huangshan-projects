"""Local-only preview server with source-change detection. No voice/API calls."""
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit
import argparse
import hashlib
import json
import threading
import urllib.request
import webbrowser

ROOT = Path(__file__).resolve().parent

class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(ROOT), **kwargs)

    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def do_GET(self):
        if urlsplit(self.path).path == "/__preview__/version":
            versions = [f"{p.relative_to(ROOT)}:{p.stat().st_mtime_ns}" for p in sorted(ROOT.rglob("*")) if p.is_file() and (p.suffix in (".html", ".css", ".js") or (p.suffix == ".png" and "assets" in p.relative_to(ROOT).parts))]
            body = json.dumps({"version": hashlib.sha256("|".join(versions).encode()).hexdigest()}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        super().do_GET()

    def log_message(self, format, *args):
        if "/__preview__/version" not in str(args):
            super().log_message(format, *args)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=8766)
    parser.add_argument("--open-browser", action="store_true")
    options = parser.parse_args()
    preview_url = f"http://127.0.0.1:{options.port}"
    try:
        server = ThreadingHTTPServer(("127.0.0.1", options.port), Handler)
    except OSError:
        # Reuse an already running instance only if its preview endpoint responds.
        try:
            with urllib.request.urlopen(preview_url + "/__preview__/version", timeout=2) as response:
                existing = json.load(response)
            if not isinstance(existing.get("version"), str):
                raise ValueError("Not a preview server")
        except Exception:
            raise SystemExit(f"Port {options.port} is unavailable. Close its process or choose --port.")
        if options.open_browser:
            webbrowser.open(preview_url)
        print("Preview already running: " + preview_url, flush=True)
        raise SystemExit(0)
    print(f"Voice pet preview: {preview_url}", flush=True)
    if options.open_browser:
        threading.Timer(0.5, lambda: webbrowser.open(preview_url)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
