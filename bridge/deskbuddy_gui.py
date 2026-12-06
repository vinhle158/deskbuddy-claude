import os
import socket
import sys
import threading
import time
import tkinter as tk
from tkinter import ttk
import http.server

# Ensure local imports work both in script and PyInstaller --onefile bundle
if getattr(sys, "frozen", False):
    sys.path.insert(0, sys._MEIPASS)
else:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import pc_stats_server as srv


class DeskBuddyApp:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("DeskBuddy Claude — PC Controller")
        self.root.geometry("450x560")
        self.root.resizable(False, False)
        self.root.configure(bg="#F8F6F0")

        self.lan_ip = srv.get_lan_ip()
        self.active_page = 0
        self.auto_cycle = True
        self.port_error = False

        self._build_ui()
        self._start_server()
        self._refresh_ui_loop()

    def _start_server(self):
        threading.Thread(target=srv.stats_worker, daemon=True).start()
        threading.Thread(target=srv.prices_worker, daemon=True).start()
        try:
            class ExclusiveServer(http.server.ThreadingHTTPServer):
                allow_reuse_address = False

                def server_bind(self):
                    if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
                        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
                    super().server_bind()

            server = ExclusiveServer(("0.0.0.0", srv.PORT), srv.Handler)
            threading.Thread(target=server.serve_forever, daemon=True).start()
        except OSError:
            self.port_error = True

    def _build_ui(self):
        # Header
        hdr = tk.Frame(self.root, bg="#EB6B2C", height=54)
        hdr.pack(fill="x")
        hdr.pack_propagate(False)
        tk.Label(
            hdr, text="DeskBuddy Claude", font=("Segoe UI", 15, "bold"),
            bg="#EB6B2C", fg="#FFFFFF"
        ).pack(side="left", padx=16)
        self.esp_badge = tk.Label(
            hdr, text="WAITING ESP32", font=("Segoe UI", 9, "bold"),
            bg="#18181B", fg="#FFFFFF", padx=10, pady=3
        )
        self.esp_badge.pack(side="right", padx=16)

        body = tk.Frame(self.root, bg="#F8F6F0", padx=16, pady=12)
        body.pack(fill="both", expand=True)

        # Bridge IP Card
        ip_card = tk.Frame(body, bg="#FFFFFF", highlightbackground="#18181B", highlightthickness=1, padx=12, pady=10)
        ip_card.pack(fill="x", pady=(0, 12))
        tk.Label(ip_card, text="PC BRIDGE IP (Enter in DeskBuddy Setup)", font=("Segoe UI", 9, "bold"), bg="#FFFFFF", fg="#6B6862").pack(anchor="w")
        ip_row = tk.Frame(ip_card, bg="#FFFFFF")
        ip_row.pack(fill="x", pady=(4, 0))
        tk.Label(ip_row, text=f"{self.lan_ip}", font=("Consolas", 15, "bold"), bg="#FFFFFF", fg="#18181B").pack(side="left")
        self.copy_btn = tk.Button(
            ip_row, text="Copy IP", font=("Segoe UI", 9, "bold"),
            bg="#EFECE4", fg="#18181B", relief="flat", padx=10, pady=3,
            command=self._copy_ip, cursor="hand2"
        )
        self.copy_btn.pack(side="right")

        # Remote Control Card
        ctrl_card = tk.Frame(body, bg="#FFFFFF", highlightbackground="#18181B", highlightthickness=1, padx=12, pady=10)
        ctrl_card.pack(fill="x", pady=(0, 12))
        tk.Label(ctrl_card, text="REMOTE CONTROL (ESP32 SCREEN)", font=("Segoe UI", 9, "bold"), bg="#FFFFFF", fg="#6B6862").pack(anchor="w", pady=(0, 8))

        btn_grid = tk.Frame(ctrl_card, bg="#FFFFFF")
        btn_grid.pack(fill="x")
        self.page_btns = []
        pages = ["1: PC Stats", "2: Net Speed", "3: Gold / Fuel", "4: Antigravity"]
        for i, title in enumerate(pages):
            b = tk.Button(
                btn_grid, text=title, font=("Segoe UI", 10, "bold"),
                bg="#EFECE4", fg="#18181B", relief="flat", pady=8,
                command=lambda idx=i: self._select_page(idx), cursor="hand2"
            )
            b.grid(row=i // 2, column=i % 2, sticky="ew", padx=3, pady=3)
            self.page_btns.append(b)
        btn_grid.columnconfigure(0, weight=1)
        btn_grid.columnconfigure(1, weight=1)

        opt_row = tk.Frame(ctrl_card, bg="#FFFFFF")
        opt_row.pack(fill="x", pady=(8, 0))
        self.cycle_btn = tk.Button(
            opt_row, text="Auto-Cycle: ON (10s)", font=("Segoe UI", 9, "bold"),
            bg="#2E604E", fg="#FFFFFF", relief="flat", padx=10, pady=5,
            command=self._toggle_cycle, cursor="hand2"
        )
        self.cycle_btn.pack(side="left", expand=True, fill="x", padx=(0, 4))

        tk.Button(
            opt_row, text="Refresh Prices", font=("Segoe UI", 9, "bold"),
            bg="#18181B", fg="#FFFFFF", relief="flat", padx=10, pady=5,
            command=self._refresh_prices, cursor="hand2"
        ).pack(side="right", expand=True, fill="x", padx=(4, 0))

        # Live Telemetry Card
        tel_card = tk.Frame(body, bg="#FFFFFF", highlightbackground="#18181B", highlightthickness=1, padx=12, pady=10)
        tel_card.pack(fill="both", expand=True)
        tk.Label(tel_card, text="LIVE TELEMETRY", font=("Segoe UI", 9, "bold"), bg="#FFFFFF", fg="#6B6862").pack(anchor="w", pady=(0, 6))

        self.lbl_pc   = tk.Label(tel_card, text="PC: --", font=("Consolas", 10), bg="#FFFFFF", fg="#18181B", anchor="w")
        self.lbl_net  = tk.Label(tel_card, text="NET: --", font=("Consolas", 10), bg="#FFFFFF", fg="#18181B", anchor="w")
        self.lbl_vn   = tk.Label(tel_card, text="VN: --", font=("Consolas", 10), bg="#FFFFFF", fg="#18181B", anchor="w")
        self.lbl_agy  = tk.Label(tel_card, text="AGY: --", font=("Consolas", 10, "bold"), bg="#FFFFFF", fg="#EB6B2C", anchor="w")
        for lbl in (self.lbl_pc, self.lbl_net, self.lbl_vn, self.lbl_agy):
            lbl.pack(fill="x", pady=4)

        self._style_page_buttons()

    def _copy_ip(self):
        self.root.clipboard_clear()
        self.root.clipboard_append(self.lan_ip)
        self.copy_btn.config(text="Copied!")
        self.root.after(1500, lambda: self.copy_btn.config(text="Copy IP"))

    def _style_page_buttons(self):
        for i, b in enumerate(self.page_btns):
            if i == self.active_page:
                b.config(bg="#EB6B2C", fg="#FFFFFF")
            else:
                b.config(bg="#EFECE4", fg="#18181B")

    def _send_remote(self, **kwargs):
        if self.port_error:
            import urllib.request
            qs = "&".join(f"{k}={v}" for k, v in kwargs.items())
            def _req():
                try:
                    urllib.request.urlopen(f"http://127.0.0.1:{srv.PORT}/api/cmd?{qs}", timeout=1)
                except Exception:
                    pass
            threading.Thread(target=_req, daemon=True).start()
        else:
            with srv.state_lock:
                srv.state["remote_seq"] += 1
                for k, v in kwargs.items():
                    srv.state[f"remote_{k}"] = v

    def _select_page(self, idx: int):
        self.active_page = idx
        self._style_page_buttons()
        self._send_remote(page=idx)

    def _toggle_cycle(self):
        self.auto_cycle = not self.auto_cycle
        cycle_val = 10 if self.auto_cycle else 0
        self.cycle_btn.config(
            text="Auto-Cycle: ON (10s)" if self.auto_cycle else "Auto-Cycle: OFF (Locked)",
            bg="#2E604E" if self.auto_cycle else "#6B6862"
        )
        self._send_remote(cycle=cycle_val)

    def _refresh_prices(self):
        threading.Thread(target=srv.fetch_prices, daemon=True).start()

    def _fmt_tok(self, n: int) -> str:
        if n >= 1_000_000:
            return f"{n/1_000_000:.2f}M"
        if n >= 1_000:
            return f"{n/1_000:.1f}K"
        return str(n)

    def _refresh_ui_loop(self):
        with srv.state_lock:
            s = dict(srv.state)

        esp_ok = (time.time() - srv.last_esp_poll) < 5.0
        if self.port_error:
            self.esp_badge.config(text="PROXY -> 8765", bg="#2E604E")
        else:
            self.esp_badge.config(
                text="ESP32 ONLINE" if esp_ok else "WAITING ESP32",
                bg="#2E604E" if esp_ok else "#18181B"
            )

        self.lbl_pc.config(text=f"PC  : CPU {s['cpu']}% | RAM {s['ram_pct']}% ({s['ram_used']}/{s['ram_tot']}G) | DSK {s['disk_pct']}%")
        self.lbl_net.config(text=f"NET : Down {s['dl_mbps']} Mbps | Up {s['ul_mbps']} Mbps")
        self.lbl_vn.config(text=f"VN  : SJC {s['sjc_buy']}/{s['sjc_sell']} | R95 {s['ron95']} | DO {s['do']}")
        agy_tag = "LIVE" if s["agy_live"] else "IDLE"
        self.lbl_agy.config(
            text=f"AGY : [{agy_tag}] IN {self._fmt_tok(s['agy_in'])} (CTX {self._fmt_tok(s['agy_ctx'])}) | OUT {self._fmt_tok(s['agy_out'])}"
        )

        self.root.after(1000, self._refresh_ui_loop)


if __name__ == "__main__":
    root = tk.Tk()
    app = DeskBuddyApp(root)
    root.mainloop()
