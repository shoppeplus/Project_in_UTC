# HƯỚNG DẪN SỬ DỤNG CHI TIẾT HỆ THỐNG GIÁM SÁT SỨC KHỎE CẦU (BRIDGE SHM EDGE AI)

Tài liệu này hướng dẫn từng bước từ lúc chuẩn bị phần cứng, khi nào cần nạp code nào, **tại sao phải làm bước đó**, cho tới lúc vận hành giám sát và bảo vệ đồ án.

---

## 1. Tổng quan luồng hoạt động (Tại sao có 2 bản firmware?)

Hệ thống trên ESP32-S3 gồm **2 chế độ firmware riêng biệt** (cấu hình trong `platformio.ini`):

| Chế độ (Environment) | Có Wi-Fi / AI? | Dùng khi nào? | Tại sao phải tách riêng? |
|---|---|---|---|
| **`datalogger`** (`DATA_LOGGER_MODE=1`) | **Không** | Khi **thu thập dữ liệu** từ mô hình cầu thật để huấn luyện AI (chỉ cần làm 1 lần cho mỗi mô hình cầu) | Tắt Wi-Fi/Web/AI giúp tiết kiệm điện, không nhiễu RF, CPU chỉ làm 1 việc là đọc MPU6050 đúng 100 Hz và gửi CSV qua USB cực kỳ ổn định. |
| **`esp32s3_ai`** (`DATA_LOGGER_MODE=0`) | **Có** (Full Edge AI + FFT + Web Dashboard) | Khi **giám sát thực tế**, thử nghiệm tạo hư hỏng và **demo bảo vệ đồ án** | Chạy toàn bộ thuật toán xử lý tín hiệu (Core 1) và suy luận AI INT8 + phát Web Dashboard không dây (Core 0) độc lập trên ESP32-S3, không cần máy tính. |

> **Tóm tắt số lần cần nạp code:** Với một mô hình cầu cố định, bạn chỉ cần nạp code đúng **2 lần**:
> 1. **Lần 1:** Nạp `datalogger` để thu dữ liệu cầu bình thường → chạy Python huấn luyện ra file `include/ai_model_data.h`.
> 2. **Lần 2:** Nạp `esp32s3_ai` (đã nhúng model AI vừa train). Từ đó về sau **không cần nạp lại code nữa** — mỗi lần bật nguồn là mạch tự chạy giám sát ngay.

---

## 2. Chuẩn bị phần cứng (Bắt buộc trước khi nạp)

### 2.1. Sơ đồ đấu nối ESP32-S3 ↔ MPU6050
| Chân MPU6050 | Chân ESP32-S3 | Ghi chú |
|---|---|---|
| `VCC` | `3V3` | Nguồn 3.3V |
| `GND` | `GND` | Mass chung |
| `SDA` | `GPIO 8` | I2C Data (`I2C_SDA_PIN` trong `include/config.h`) |
| `SCL` | `GPIO 9` | I2C Clock (`I2C_SCL_PIN` trong `include/config.h`) |

### 2.2. Hai lưu ý phần cứng sống còn
1. **Gắn tụ lọc nguồn `3V3` – `GND`:**
   - **Làm gì:** Gắn cố định 1 tụ hóa **470 µF – 1000 µF** song song vào chân `3V3` (cực `+`) và `GND` (cực `-`) ngay sát board ESP32-S3.
   - **Tại sao:** Khi bật Wi-Fi, mạch RF trên ESP32-S3 hút dòng đỉnh đột ngột (~400–500 mA). Nếu không có tụ này, đường 3.3V trên board bị sụt áp gây reset liên tục (`BROWNOUT_RST` hoặc `TG1WDT_SYS_RST`).
2. **Cách gắn cảm biến lên mô hình cầu:**
   - **Làm gì:** Dán chặt MPU6050 vào **chính giữa nhịp dầm** bằng keo cứng (502 / Epoxy) hoặc bắt vít, đặt **nằm phẳng (trục Z hướng thẳng lên trên)**.
   - **Tại sao:** Nếu dùng băng dính xốp 2 mặt hoặc đặt lỏng, lớp xốp sẽ hấp thụ mất rung động tần số cao và làm sai lệch phổ FFT. Trục Z phải thẳng đứng vì thuật toán trích xuất gia tốc đứng (`az`) để phát hiện dao động uốn của dầm cầu.

---

## 3. Giai đoạn 1: Nạp `datalogger` & Thu dữ liệu cầu thật (Lần nạp 1)

### Khi nào làm bước này?
- Làm **sau khi đã hoàn thiện mô hình cầu và dán cố định MPU6050**.
- Chỉ cần làm lại nếu bạn **đổi sang mô hình cầu khác** hoặc **thay đổi vị trí/cách gắn cảm biến**.

### Tại sao phải làm bước này?
Mỗi mô hình cầu có hình dạng, vật liệu, chiều dài và tần số dao động riêng khác nhau. File `include/ai_model_data.h` mặc định ban đầu chỉ là dữ liệu giả lập (nên nếu chạy luôn trên cầu thật sẽ báo nhầm `WARNING`/`DANGER`). AI (Autoencoder) cần học phổ rung động **bình thường của chính cây cầu bạn làm** thì mới phân biệt được đâu là bình thường và đâu là bất thường.

### Các bước thực hiện
1. **Nạp firmware Data Logger lên ESP32-S3:**
   ```powershell
   C:\Users\Nam_Kun\.platformio\penv\Scripts\pio.exe run -e datalogger -t upload
   ```
   *(Kiểm tra nhanh bằng Serial Monitor `115200`: nếu thấy dòng `DATA LOGGER MODE (100 Hz)` và liên tục các dòng số `timestamp_ms,accX,accY,accZ` là thành công. **Nhớ đóng Serial Monitor** trước khi chạy Python để không bị tranh cổng COM.)*

2. **Kích hoạt môi trường Python & cài thư viện (chỉ làm lần đầu):**
   ```powershell
   cd ai_training
   ..\.venv\Scripts\Activate.ps1
   pip install -r requirements.txt
   ```

3. **Thu tập 1 — Nhiễu nền khi cầu đứng yên (`idle_noise.csv`):**
   - **Cách làm:** Để mô hình cầu **đứng yên hoàn toàn** (không chạm tay, không chạy xe, không rung bàn) trong 90 giây (thay `COM3` bằng cổng COM thực tế của ESP32-S3):
     ```powershell
     python collect_data.py --port COM3 --duration 90 --output data/idle_noise.csv
     ```
   - **Tại sao cần tập này:** Để tự động tính ngưỡng **`RMS_NOISE_THRESHOLD`**. Khi giám sát, nếu cầu đứng yên (rung động < ngưỡng nhiễu), hệ thống sẽ giữ trạng thái **`IDLE`** và không đưa nhiễu trắng vào AI tránh báo động giả.

4. **Thu tập 2 — Cầu hoạt động bình thường (`normal_bridge_data.csv`):**
   - **Cách làm:** Giữ cầu nguyên vẹn (ốc siết chặt, không lỗi), cho xe mô hình lăn qua lại nhiều lần với tốc độ/tải trọng bình thường, hoặc kích rung nhẹ tự nhiên trong 10–15 phút (`600`–`900` giây):
     ```powershell
     python collect_data.py --port COM3 --duration 900 --output data/normal_bridge_data.csv
     ```
   - **Tại sao cần tập này:** Đây là dữ liệu "chuẩn khỏe mạnh" để mạng Autoencoder học cách tái tạo phổ FFT bình thường của cầu.

---

## 4. Giai đoạn 2: Huấn luyện AI trên máy tính & Xuất `ai_model_data.h`

### Khi nào làm bước này?
- Ngay sau khi thu xong 2 file `data/idle_noise.csv` và `data/normal_bridge_data.csv` ở Giai đoạn 1.

### Tại sao phải làm bước này?
ESP32-S3 là vi điều khiển nên không tự huấn luyện (train) mạng nơ-ron trực tiếp được. Ta huấn luyện mô hình **Autoencoder** trên máy tính bằng TensorFlow, sau đó lượng tử hóa sang **INT8** (chỉ còn ~14 KB) và đóng gói thành mảng byte C++ ghi đè vào `include/ai_model_data.h` kèm 4 ngưỡng chuẩn (`RMS_NOISE_THRESHOLD`, `ANOMALY_THRESHOLD_WARNING`, `ANOMALY_THRESHOLD_DANGER`, `HEALTH_DECAY_K`).

### Lệnh thực hiện
```powershell
cd ai_training
python train_autoencoder.py --normal data/normal_bridge_data.csv --idle data/idle_noise.csv
```
*(Nếu chỉ muốn test nhanh pipeline trước khi có mô hình cầu thật, có thể chạy `python train_autoencoder.py --synthetic`.)*

Sau khi chạy xong, kiểm tra terminal báo đã ghi thành công file **`../include/ai_model_data.h`**.

---

## 5. Giai đoạn 3: Nạp `esp32s3_ai` để Giám sát thực tế (Lần nạp 2)

### Khi nào làm bước này?
- Ngay sau khi `train_autoencoder.py` cập nhật xong file `include/ai_model_data.h`.

### Tại sao phải nạp lại code ở đây?
Vì file `include/ai_model_data.h` là mã nguồn C++, phải biên dịch (build) và nạp lại `esp32s3_ai` thì trọng số AI mới và các ngưỡng cảnh báo mới mới được ghi vào bộ nhớ Flash của ESP32-S3.

### Cấu hình Wi-Fi trước khi nạp (trong `include/config.h`)
- **Khuyên dùng khi đi demo / bảo vệ đồ án (Chế độ AP độc lập — offline 100%):**
  Để trống `WIFI_STA_SSID`:
  ```cpp
  #define WIFI_STA_SSID ""
  #define WIFI_STA_PASSWORD ""
  ```
  ESP32-S3 sẽ bật ngay Wi-Fi **`BridgeSHM-AI`** (mật khẩu **`12345678`**), địa chỉ luôn cố định là **`http://192.168.4.1`** (không bị router/Wi-Fi trường chặn và không mất 8 giây chờ STA timeout).
- **Nếu muốn kết nối Wi-Fi router nhà/phòng lab (Chế độ STA):**
  Điền tên và mật khẩu Wi-Fi vào `WIFI_STA_SSID` và `WIFI_STA_PASSWORD`. Nếu sau 8 giây không kết nối được, mạch vẫn tự chuyển về AP `BridgeSHM-AI`.

### Lệnh nạp & kiểm tra
```powershell
C:\Users\Nam_Kun\.platformio\penv\Scripts\pio.exe run -e esp32s3_ai -t upload -t monitor
```

### Quy trình bật mạch & xem Dashboard hàng ngày (KHÔNG cần nạp lại code)
1. Cấp nguồn cho ESP32-S3 (qua USB hoặc sạc dự phòng/pin 5V).
2. **Giữ yên mô hình cầu trong 2 giây đầu** để cảm biến hiệu chuẩn offset tĩnh (`Hieu chuan xong (200 mau)`).
3. Dùng điện thoại hoặc laptop kết nối Wi-Fi **`BridgeSHM-AI`** (mật khẩu `12345678`). *(Nếu dùng điện thoại, tạm tắt 4G để tránh máy tự chuyển mạng.)*
4. Mở trình duyệt và truy cập **`http://192.168.4.1`** (gõ rõ `http://`, không dùng `https://`).

### Ý nghĩa các trạng thái trên Dashboard
- **`IDLE`:** Cầu đang đứng yên (độ rung `RMS < RMS_NOISE_THRESHOLD`).
- **`NORMAL` (`HI` ~ 85–100%):** Cầu đang có rung động/tải chạy qua và phổ tần số khớp với trạng thái khỏe mạnh đã học.
- **`WARNING`:** Phổ rung động bắt đầu lệch khỏi mẫu bình thường (`Score >= ANOMALY_THRESHOLD_WARNING`), dấu hiệu kết cấu suy giảm nhẹ (lỏng ốc, lệch tải...).
- **`DANGER`:** Sai số tái tạo rất cao (`Score >= ANOMALY_THRESHOLD_DANGER`), cảnh báo hư hỏng nghiêm trọng.

---

## 6. Giai đoạn 4: Kiểm thử kịch bản hư hỏng & Xuất số liệu báo cáo

### Khi nào làm bước này?
- Khi bạn cần đo độ chính xác thực tế (Accuracy, Precision, Recall, F1-Score, ROC-AUC) để đưa vào báo cáo đồ án.

### Tại sao cần bước này?
Trong đồ án kỹ thuật, chỉ nhìn Dashboard chuyển màu là chưa đủ thuyết phục hội đồng — cần có bảng số liệu định lượng chứng minh AI phân biệt tốt giữa cầu bình thường và cầu hư hỏng.

### Cách thực hiện
1. Thử nghiệm trực tiếp ở chế độ **`esp32s3_ai`** (quay video / chụp màn hình Dashboard) với các kịch bản từ nhẹ đến phá hủy:
   - Kịch bản 1: **Nới lỏng ốc gối đỡ** (có thể siết lại được).
   - Kịch bản 2: **Kẹp thêm vật nặng lệch tâm** lên dầm cầu.
   - Kịch bản 3: **Tạo vết khía nhỏ** trên dầm (làm cuối cùng vì không hoàn nguyên được).
2. Nếu muốn xuất bảng KPI bằng Python: nạp lại `datalogger` để thu thêm 1–2 phút `data/normal_test.csv` (tập test cầu bình thường mới) và `data/fault_loose_bolt.csv` (tập dữ liệu lúc tạo lỗi), rồi chạy:
   ```powershell
   cd ai_training
   python evaluate_faults.py --normal data/normal_test.csv --fault data/fault_loose_bolt.csv --t-warning <GIA_TRI_ANOMALY_THRESHOLD_WARNING>
   ```
   *(Lấy giá trị `<GIA_TRI_ANOMALY_THRESHOLD_WARNING>` ngay trong dòng `#define ANOMALY_THRESHOLD_WARNING` của file `include/ai_model_data.h`.)*
3. Sau khi thu xong dữ liệu đánh giá, nạp lại `esp32s3_ai` một lần cuối để sẵn sàng mang đi bảo vệ.

---

## 7. Xử lý nhanh các lỗi thường gặp

| Hiện tượng | Nguyên nhân | Cách khắc phục |
|---|---|---|
| Mạch reset liên tục (`BROWNOUT_RST` / `TG1WDT_SYS_RST`) khi bật Wi-Fi | Sụt áp nguồn 3.3V lúc mạch RF khởi động | Kiểm tra lại tụ hóa **470–1000 µF** gắn ở chân `3V3`–`GND`, dùng cáp USB ngắn/tốt hoặc nguồn 5V ổn định. |
| Không vào được `http://10.x.x.x` khi nối Wi-Fi ngoài | Wi-Fi trường/hotspot bật chặn giao tiếp nội bộ (AP Isolation) hoặc trình duyệt tự đổi sang `https://` | Chuyển sang chế độ AP độc lập (`WIFI_STA_SSID ""`), bắt Wi-Fi `BridgeSHM-AI` và gõ đúng `http://192.168.4.1`. |
| Cầu bình thường nhưng Dashboard báo `WARNING` / `DANGER` | Đang dùng `ai_model_data.h` mẫu (chưa train bằng dữ liệu cầu thật) hoặc cảm biến bị lệch/lỏng | Thực hiện lại **Giai đoạn 1 → 2 → 3** trên chính mô hình cầu thật. |
| Python `collect_data.py` báo không mở được cổng `COMx` | Serial Monitor trong VS Code/PlatformIO vẫn đang mở | Đóng tab Serial Monitor rồi chạy lại lệnh Python. |
| Lúc mới bật nguồn thấy `offX` hoặc `offY` lớn (~0.9g) | Cảm biến bị đặt nghiêng trong 2 giây hiệu chuẩn ban đầu | Đặt cảm biến nằm phẳng (trục Z hướng lên) rồi nhấn nút `RST` trên ESP32-S3. |
