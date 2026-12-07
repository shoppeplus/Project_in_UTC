# Bridge SHM Edge AI trên ESP32-S3 + MPU6050

Hệ thống giám sát sức khỏe cầu (Structural Health Monitoring) hợp nhất trên 1 board **ESP32-S3**, tích hợp **Autoencoder lượng tử hóa INT8 (TFLite Micro)** và **WebSocket Dashboard nhúng hoạt động offline**.

## Sơ đồ đấu nối phần cứng (mặc định trong `include/config.h`)

| MPU6050 | ESP32-S3 | Ghi chú |
|---|---|---|
| VCC | 3.3V | Nguồn 3.3V ổn định |
| GND | GND | Mass chung |
| SDA | GPIO 8 | I2C Data (`I2C_SDA_PIN`) |
| SCL | GPIO 9 | I2C Clock (`I2C_SCL_PIN`) |
| INT *(tùy chọn)* | GPIO 4 | Đặt `USE_MPU_INT_PIN = 1` trong `include/config.h` nếu đấu dây |

> **Lưu ý gắn cảm biến:** Dùng keo cứng (502/Epoxy) hoặc bắt vít trực tiếp vào chính giữa nhịp dầm; **không** dùng băng dính xốp hai mặt.

---

## Quy trình triển khai theo 4 giai đoạn

### Giai đoạn 1: Nạp Firmware Data Logger & Thu thập dữ liệu ($100\text{ Hz}$)
```bash
# Nạp chế độ Data Logger lên ESP32-S3
pio run -e datalogger -t upload

# Cài thư viện Python (lần đầu)
cd ai_training
pip install -r requirements.txt

# 1) Thu 1-2 phút cầu đứng yên hoàn toàn để đo nhiễu nền (RMS Gate)
python collect_data.py --port COM3 --duration 90 --output data/idle_noise.csv

# 2) Thu 15-20 phút cầu bình thường (có xe/tải lăn qua nhiều mức, rung nhẹ)
python collect_data.py --port COM3 --duration 900 --output data/normal_bridge_data.csv
```

### Giai đoạn 2: Huấn luyện Autoencoder INT8 & Xuất `ai_model_data.h`
```bash
cd ai_training

# Huấn luyện trên dữ liệu thật (tự động ghi đè ../include/ai_model_data.h)
python train_autoencoder.py --normal data/normal_bridge_data.csv --idle data/idle_noise.csv

# Hoặc chạy thử nghiệm nhanh bằng dữ liệu giả lập trước khi làm cầu vật lý:
python train_autoencoder.py --synthetic
```

### Giai đoạn 3: Nạp Firmware Edge AI + Web Dashboard lên ESP32-S3
```bash
pio run -e esp32s3_ai -t upload
pio device monitor
```
* Mở Wi-Fi trên điện thoại/laptop, kết nối tới mạng **`BridgeSHM-AI`** (mật khẩu: `12345678`).
* Truy cập **`http://192.168.4.1`** để xem Health Index, phổ FFT ($1 - 25\text{ Hz}$) và Anomaly Score thời gian thực.

### Giai đoạn 4: Kiểm thử kịch bản hư hỏng & Xuất KPI báo cáo
1. Thực hiện lần lượt: **nới lỏng ốc gối đỡ** $\rightarrow$ **kẹp vật nặng lệch tâm** $\rightarrow$ **tạo vết khía nhỏ** (sau cùng).
2. Thu thêm CSV cho tập test bình thường và từng kịch bản lỗi, sau đó chạy:
```bash
cd ai_training
python evaluate_faults.py --normal data/normal_test.csv --fault data/fault_loose_bolt.csv --t-warning <T_WARNING>
```
