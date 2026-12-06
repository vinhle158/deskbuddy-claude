# DeskBuddy Claude — Màn hình Vibe Coding cho ESP32

> **[English](README.md)** | **Tiếng Việt**

Màn hình để bàn phong cách E-Ink với nhân vật **Claude Code Buddy** đeo kính râm pixel *"Deal With It"*, ngồi gõ bàn phím cơ 65% trên **1× ESP32 + 1× LCD ST7789 2.5" (240×320)** — không cần nút bấm ngoài, loa hay remote Bluetooth.

## Tính năng chính

- **4 trang thông tin trực tiếp** (tự động chuyển mỗi 10 giây, hoặc bấm nhanh nút `BOOT` trên mạch):
  1. **Trang 1 (`1:PC`)**: `% CPU`, `% RAM` (`GB đang dùng / tổng`), `% Ổ đĩa`.
  2. **Trang 2 (`2:NET`)**: Tốc độ **Download / Upload** theo thời gian thực (`KB/s` / `Mbps`) kèm biểu đồ cột.
  3. **Trang 3 (`3:VN`)**: Giá vàng (**SJC / Nhẫn 9999**) và giá xăng dầu (**RON 95, E5, Dầu DO**) mới nhất.
  4. **Trang 4 (`4:AGY`)**: Luồng **Input Token** (`CTX` hiện tại), **Output Token** (`LAST` bước gần nhất) và biểu đồ cột của **Antigravity** đang chạy trên máy.
- **Tích hợp sẵn Onboarding Wi-Fi (Captive Portal):** Không cần ghi cứng mật khẩu Wi-Fi trong code. Chỉ cần kết nối vào Wi-Fi **`DeskBuddy-Setup`** và nhập cấu hình tại `http://192.168.4.1`.
- **Hoạt ảnh Vibe Coding:** Tốc độ gõ phím tự tăng khi CPU hoặc lưu lượng mạng cao.
- **Xem trước trên trình duyệt:** Mở file [`preview/claude_vibe_preview.html`](preview/claude_vibe_preview.html) để xem trước đúng tỉ lệ `320×240` trước khi nạp.

---

## 🤖 Cài đặt bằng 1 Prompt duy nhất cho AI Agent

Nếu bạn đang dùng AI Agent (Claude Code, Antigravity, Cursor, Codex...), hãy mở thư mục repo này và dán **1 prompt duy nhất** dưới đây:

```text
Hãy cài đặt DeskBuddy Claude lên ESP32 + LCD ST7789 240x320 đang cắm vào máy từ repository này:
1. Tự động dò cổng COM/tty và loại chip ESP32 đang kết nối (ESP32-C3 / ESP32 / ESP32-S3).
2. Chỉ hỏi tôi sơ đồ chân GPIO nối với màn hình ST7789 (SCK, MOSI, CS, DC, RST, BL) nếu khác với mặc định trong firmware/deskbuddy/deskbuddy.ino.
3. Cài thư viện Python (bridge/requirements.txt), chạy ngầm bridge/pc_stats_server.py và in ra địa chỉ IP LAN của máy tính.
4. Kiểm tra/cài đặt thư viện LovyanGFX và ArduinoJson, biên dịch firmware/deskbuddy/deskbuddy.ino và nạp thẳng vào ESP32.
5. Kiểm tra log khởi động sạch lỗi, sau đó hướng dẫn tôi kết nối Wi-Fi "DeskBuddy-Setup" (http://192.168.4.1) để hoàn tất onboarding.
```

---

## 🛠️ Phần cứng & Sơ đồ đấu nối

Bạn chỉ cần **1 mạch ESP32** (đã test chuẩn trên **ESP32-C3**) và **1 màn hình SPI ST7789 240×320**:

| Chân ST7789 | GPIO mặc định (ESP32-C3) | Ghi chú |
| :--- | :--- | :--- |
| `SCK` / `SCL` | `GPIO 2` | Xung nhịp SPI |
| `MOSI` / `SDA` | `GPIO 3` | Dữ liệu SPI |
| `DC` | `GPIO 4` | Data / Command |
| `RST` | `GPIO 5` | Reset |
| `CS` | `GPIO 7` | Chip Select |
| `BL` / `BLK` | `3.3V` (hoặc `-1` trong code) | Sửa `PIN_BL` trong `deskbuddy.ino` nếu nối vào GPIO |
| `VCC` / `GND` | `3.3V` / `GND` | Nguồn |

*(Bạn có thể đổi lại các chân GPIO ở phần đầu file [`firmware/deskbuddy/deskbuddy.ino`](firmware/deskbuddy/deskbuddy.ino).)*

---

## 📦 Hướng dẫn cài đặt & Onboarding thủ công

### Bước 1: Chạy PC Bridge & Bộ điều khiển
Cách A (Windows GUI — Khuyên dùng): Mở trực tiếp file **`dist/DeskBuddy.exe`** (đã tích hợp sẵn server, xem thông số trực tiếp và nút chuyển trang từ xa).

Cách B (Chạy bằng Python, Windows / macOS / Linux):

```bash
cd bridge
pip install -r requirements.txt
python deskbuddy_gui.py   # Giao diện đồ họa + Server
# hoặc: python pc_stats_server.py
```

Ghi lại **Bridge IP** hiện trên terminal (ví dụ `192.168.1.100`). Đảm bảo tường lửa cho phép kết nối nội bộ qua cổng `8765`.

### Bước 2: Nạp Firmware lên ESP32
1. Mở **Arduino IDE** (hoặc `arduino-cli`), cài gói board **esp32**.
2. Cài 2 thư viện: **`LovyanGFX`** và **`ArduinoJson`**.
3. Mở [`firmware/deskbuddy/deskbuddy.ino`](firmware/deskbuddy/deskbuddy.ino), kiểm tra lại các chân GPIO ở đầu file rồi bấm **Upload** (với ESP32-C3 dùng USB trực tiếp, bật `USB CDC On Boot`).

### Bước 3: Onboarding Wi-Fi lần đầu
1. Lần đầu khởi động (hoặc bất cứ lúc nào bạn **nhấn giữ nút `BOOT` / `IO9` trong 3 giây**), màn hình sẽ hiện hướng dẫn và phát Wi-Fi tên **`DeskBuddy-Setup`**.
2. Dùng điện thoại hoặc máy tính kết nối vào Wi-Fi **`DeskBuddy-Setup`** (mật khẩu: `12345678`).
3. Mở trình duyệt truy cập **`http://192.168.4.1`**.
4. Nhập **Wi-Fi SSID**, **Mật khẩu Wi-Fi**, và **PC Bridge IP**, rồi bấm **Save & Reboot**.
5. Mạch tự khởi động lại, kết nối Wi-Fi và bắt đầu hiển thị Claude Vibe Coding!
