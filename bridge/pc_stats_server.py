import glob
import http.server
import json
import os
import re
import socket
import threading
import time
import urllib.request
import psutil

PORT = int(os.environ.get("DESKBUDDY_PORT", "8765"))

state_lock = threading.Lock()
state = {
    "pc": socket.gethostname(),
    "cpu": 0.0,
    "ram_pct": 0.0,
    "ram_used": 0.0,
    "ram_tot": 0.0,
    "disk_pct": 0.0,
    "dl_mbps": 0.0,
    "ul_mbps": 0.0,
    "sjc_buy": "--",
    "sjc_sell": "--",
    "nhan_buy": "--",
    "nhan_sell": "--",
    "ron95": "--",
    "e5": "--",
    "do": "--",
    "price_ts": "--:--",
    "agy_in": 0,
    "agy_out": 0,
    "agy_ctx": 0,
    "agy_last_out": 0,
    "agy_hist": [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
    "agy_live": False,
    "remote_seq": 0,
    "remote_page": -1,
    "remote_cycle": -1
}

last_esp_poll = 0.0

_agy_cache = {"path": None, "mtime": 0.0, "size": 0}


def get_lan_ip():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"


def update_antigravity_tokens():
    base = os.environ.get("ANTIGRAVITY_DIR", os.path.expanduser("~/.gemini/antigravity"))
    pattern = os.path.join(base, "brain", "*", ".system_generated", "logs", "transcript.jsonl")
    logs = glob.glob(pattern)
    if not logs:
        return
    latest = max(logs, key=os.path.getmtime)
    st = os.stat(latest)
    live = (time.time() - st.st_mtime) < 60.0

    if latest == _agy_cache["path"] and st.st_mtime == _agy_cache["mtime"] and st.st_size == _agy_cache["size"]:
        with state_lock:
            state["agy_live"] = live
        return

    tot_in = 0
    tot_out = 0
    last_ctx = 0
    last_out = 0
    hist = []
    try:
        with open(latest, "r", encoding="utf-8", errors="ignore") as f:
            for line in f:
                line = line.strip()
                if not line:
                    continue
                d = json.loads(line)
                if "input_tokens" in d or "output_tokens" in d:
                    in_t = int(d.get("input_tokens") or 0)
                    ca_t = int(d.get("cache_read_tokens") or 0)
                    out_t = int(d.get("output_tokens") or 0)
                    tot_in += in_t
                    tot_out += out_t
                    last_ctx = in_t + ca_t
                    last_out = out_t
                    hist.append(out_t)
    except Exception:
        return

    _agy_cache["path"] = latest
    _agy_cache["mtime"] = st.st_mtime
    _agy_cache["size"] = st.st_size

    hist = ([0] * 11 + hist)[-11:]
    with state_lock:
        state["agy_in"] = tot_in
        state["agy_out"] = tot_out
        state["agy_ctx"] = last_ctx
        state["agy_last_out"] = last_out
        state["agy_hist"] = hist
        state["agy_live"] = live


def stats_worker():
    root_path = "C:\\" if os.name == "nt" else "/"
    prev_net = psutil.net_io_counters()
    prev_t = time.time()
    psutil.cpu_percent(interval=None)
    while True:
        time.sleep(1.0)
        now_t = time.time()
        dt = max(0.1, now_t - prev_t)
        now_net = psutil.net_io_counters()

        dl_bps = (now_net.bytes_recv - prev_net.bytes_recv) * 8.0 / dt
        ul_bps = (now_net.bytes_sent - prev_net.bytes_sent) * 8.0 / dt
        prev_net = now_net
        prev_t = now_t

        cpu = psutil.cpu_percent(interval=None)
        vm = psutil.virtual_memory()
        disk = psutil.disk_usage(root_path)

        with state_lock:
            state["cpu"] = round(cpu, 1)
            state["ram_pct"] = round(vm.percent, 1)
            state["ram_used"] = round(vm.used / (1024 ** 3), 1)
            state["ram_tot"] = round(vm.total / (1024 ** 3), 1)
            state["disk_pct"] = round(disk.percent, 1)
            state["dl_mbps"] = round(max(0.0, dl_bps / 1_000_000.0), 2)
            state["ul_mbps"] = round(max(0.0, ul_bps / 1_000_000.0), 2)

        update_antigravity_tokens()


def fetch_prices():
    headers = {"User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36"}
    try:
        req = urllib.request.Request("https://edge-api.pnj.io/ecom-frontend/v1/get-gold-price?zone=00", headers=headers)
        with urllib.request.urlopen(req, timeout=6) as r:
            data = json.loads(r.read().decode("utf-8"))
            for item in data.get("data", []):
                code = item.get("masp", "")
                if code == "SJC":
                    with state_lock:
                        state["sjc_buy"] = f"{item['giamua']/100:.1f}"
                        state["sjc_sell"] = f"{item['giaban']/100:.1f}"
                elif code == "N24K":
                    with state_lock:
                        state["nhan_buy"] = f"{item['giamua']/100:.1f}"
                        state["nhan_sell"] = f"{item['giaban']/100:.1f}"
    except Exception as e:
        print("[GOLD ERR]", e)

    try:
        req = urllib.request.Request("https://webgia.com/gia-xang-dau/petrolimex/", headers=headers)
        with urllib.request.urlopen(req, timeout=6) as r:
            body = r.read().decode("utf-8", errors="ignore")
            idx = body.find("<table")
            if idx != -1:
                tbl = " ".join(re.sub(r"<[^>]+>", " ", body[idx:idx + 3500]).split())
                m95 = re.search(r"RON\s*95.{0,25}?(\d{2}\.\d{3})", tbl, re.I)
                me5 = re.search(r"E5\s*RON\s*92.{0,25}?(\d{2}\.\d{3})", tbl, re.I)
                mdo = re.search(r"DO\s*0,05S.{0,25}?(\d{2}\.\d{3})", tbl, re.I)
                with state_lock:
                    if m95: state["ron95"] = m95.group(1)
                    if me5: state["e5"] = me5.group(1)
                    if mdo: state["do"] = mdo.group(1)
    except Exception as e:
        print("[FUEL ERR]", e)

    with state_lock:
        state["price_ts"] = time.strftime("%H:%M")


def prices_worker():
    while True:
        fetch_prices()
        time.sleep(300)


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        global last_esp_poll
        if self.path.startswith("/api/cmd"):
            # Local GUI proxy command: /api/cmd?page=1&cycle=10
            import urllib.parse
            qs = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
            with state_lock:
                state["remote_seq"] += 1
                if "page" in qs:
                    state["remote_page"] = int(qs["page"][0])
                if "cycle" in qs:
                    state["remote_cycle"] = int(qs["cycle"][0])
        else:
            last_esp_poll = time.time()
            if self.path.startswith("/api/refresh"):
                fetch_prices()
        with state_lock:
            payload = json.dumps(state).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, format, *args):
        pass


if __name__ == "__main__":
    threading.Thread(target=stats_worker, daemon=True).start()
    threading.Thread(target=prices_worker, daemon=True).start()
    lan_ip = get_lan_ip()
    print("==================================================")
    print(" DeskBuddy Claude - PC Bridge Server Running")
    print(f" Bridge IP  : {lan_ip}")
    print(f" Bridge Port: {PORT}")
    print(f" Test URL   : http://{lan_ip}:{PORT}/api/status")
    print("==================================================")
    class ExclusiveServer(http.server.ThreadingHTTPServer):
        allow_reuse_address = False

        def server_bind(self):
            if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
                self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
            super().server_bind()

    ExclusiveServer(("0.0.0.0", PORT), Handler).serve_forever()
