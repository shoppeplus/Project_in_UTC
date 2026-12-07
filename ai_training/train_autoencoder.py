#!/usr/bin/env python3
"""
Giai doan 2: Trich xuat dac trung FFT (khop 100% voi C++), huan luyen Dense Autoencoder,
luong tu hoa INT8 (TensorFlow Lite) va tu dong xuat file include/ai_model_data.h + golden_vectors.json.

Vi du chay:
  # Chay voi du lieu that:
  python train_autoencoder.py --normal data/normal_bridge_data.csv --idle data/idle_noise.csv

  # Chay thu nghiem pipeline bang du lieu gia lap (truoc khi co mo hinh cau vat ly):
  python train_autoencoder.py --synthetic
"""

import argparse
import json
import os
import numpy as np
import pandas as pd
import tensorflow as tf
from tensorflow import keras

# =====================================================================
# Hang so DSP (PHAI KHOP 100% VOI include/config.h va src/dsp_pipeline.cpp)
# =====================================================================
SAMPLE_RATE_HZ = 100
FFT_SIZE = 256
FFT_HOP_SIZE = 128
FFT_BIN_START = 1
FFT_BIN_END = 64
AI_FEATURE_DIM = FFT_BIN_END - FFT_BIN_START + 1  # 64 bins (0.39 Hz .. 25.0 Hz)
EPS = 1e-6


def extract_window_feature(window_z: np.ndarray):
    """Xu ly 1 cua so 256 mau truc Z khop tuyet doi voi DSPPipeline::processWindow()."""
    centered = window_z.astype(np.float32) - np.mean(window_z, dtype=np.float32)
    rms = float(np.sqrt(np.mean(centered ** 2)))
    hann = np.hanning(FFT_SIZE).astype(np.float32)
    fft_mag = np.abs(np.fft.rfft(centered * hann))[FFT_BIN_START : FFT_BIN_END + 1].astype(np.float32)
    l2_norm = float(np.linalg.norm(fft_mag)) + EPS
    spec_norm = (fft_mag / l2_norm).astype(np.float32)
    return rms, spec_norm, fft_mag


def segment_signal(az: np.ndarray, rms_threshold: float):
    """Cat tin hieu truc Z thanh cac cua so 256 mau (overlap 50%) va loc theo RMS Gate."""
    windows = []
    features = []
    rms_list = []

    for start in range(0, len(az) - FFT_SIZE + 1, FFT_HOP_SIZE):
        win = az[start : start + FFT_SIZE]
        rms, spec_norm, _ = extract_window_feature(win)
        rms_list.append(rms)
        if rms >= rms_threshold:
            windows.append(win.astype(np.float32))
            features.append(spec_norm)

    return np.array(windows, dtype=np.float32), np.array(features, dtype=np.float32), np.array(rms_list, dtype=np.float32)


def generate_synthetic_data(duration_sec: int = 900, seed: int = 42):
    """Tao du lieu gia lap mo hinh cau binh thuong (f1 ~ 7.8 Hz, f2 ~ 16.4 Hz) de test pipeline."""
    rng = np.random.default_rng(seed)
    n_idle = 60 * SAMPLE_RATE_HZ
    idle_z = 1.0 + rng.normal(0.0, 0.0025, size=n_idle)

    n_total = duration_sec * SAMPLE_RATE_HZ
    t = np.arange(n_total) / SAMPLE_RATE_HZ
    az = 1.0 + rng.normal(0.0, 0.0025, size=n_total)

    # Mo phong cac dot kich thich (xe lan qua / gio) voi bien do thay doi manh nhung tan so rieng on dinh
    for _ in range(duration_sec // 5):
        t0 = rng.integers(0, n_total - 400)
        dur = rng.integers(150, 400)
        amp1 = rng.uniform(0.015, 0.12)
        amp2 = amp1 * rng.uniform(0.2, 0.5)
        f1 = rng.normal(7.8, 0.15)
        f2 = rng.normal(16.4, 0.25)
        local_t = np.arange(dur) / SAMPLE_RATE_HZ
        envelope = np.sin(np.pi * np.linspace(0, 1, dur)) * np.exp(-0.4 * local_t)
        sig = envelope * (amp1 * np.sin(2 * np.pi * f1 * local_t) + amp2 * np.sin(2 * np.pi * f2 * local_t))
        az[t0 : t0 + dur] += sig

    return idle_z.astype(np.float32), az.astype(np.float32)


def build_autoencoder(input_dim: int = AI_FEATURE_DIM) -> keras.Model:
    reg = keras.regularizers.l2(1e-4)
    inp = keras.Input(shape=(input_dim,), name="fft_input")
    x = keras.layers.Dense(32, activation="relu", kernel_regularizer=reg)(inp)
    x = keras.layers.Dropout(0.1)(x)
    x = keras.layers.Dense(16, activation="relu", kernel_regularizer=reg)(x)
    bottleneck = keras.layers.Dense(8, activation="relu", kernel_regularizer=reg, name="bottleneck")(x)
    x = keras.layers.Dense(16, activation="relu", kernel_regularizer=reg)(bottleneck)
    x = keras.layers.Dropout(0.1)(x)
    x = keras.layers.Dense(32, activation="relu", kernel_regularizer=reg)(x)
    out = keras.layers.Dense(input_dim, activation="linear", name="fft_recon")(x)

    model = keras.Model(inp, out, name="bridge_shm_autoencoder")
    model.compile(optimizer=keras.optimizers.Adam(learning_rate=1e-3), loss="mse")
    return model


def convert_to_int8_tflite(model: keras.Model, x_train: np.ndarray) -> bytes:
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]

    def representative_dataset():
        sample_count = min(300, len(x_train))
        indices = np.linspace(0, len(x_train) - 1, sample_count, dtype=int)
        for i in indices:
            yield [x_train[i : i + 1].astype(np.float32)]

    converter.representative_dataset = representative_dataset
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    return converter.convert()


def evaluate_tflite_int8_mse(tflite_bytes: bytes, x_data: np.ndarray) -> np.ndarray:
    """Tinh MSE bang dung bo suy luan TFLite INT8 (khop 100% voi ESP32-S3)."""
    interpreter = tf.lite.Interpreter(model_content=tflite_bytes)
    interpreter.allocate_tensors()
    in_det = interpreter.get_input_details()[0]
    out_det = interpreter.get_output_details()[0]

    in_scale, in_zp = in_det["quantization"]
    out_scale, out_zp = out_det["quantization"]

    mses = np.zeros(len(x_data), dtype=np.float32)
    for i, feat in enumerate(x_data):
        q_in = np.clip(np.round(feat / in_scale) + in_zp, -128, 127).astype(np.int8)
        interpreter.set_tensor(in_det["index"], q_in.reshape(1, -1))
        interpreter.invoke()
        q_out = interpreter.get_tensor(out_det["index"]).reshape(-1)
        recon = (q_out.astype(np.float32) - out_zp) * out_scale
        mses[i] = float(np.mean((feat - recon) ** 2))
    return mses


def export_cpp_header(
    out_path: str,
    tflite_bytes: bytes,
    rms_threshold: float,
    t_warning: float,
    t_danger: float,
    decay_k: float,
):
    hex_lines = []
    for i in range(0, len(tflite_bytes), 12):
        chunk = tflite_bytes[i : i + 12]
        hex_lines.append("    " + ", ".join(f"0x{b:02x}" for b in chunk))
    array_body = ",\n".join(hex_lines)

    content = f"""#pragma once

#include <stddef.h>
#include <stdint.h>

// =====================================================================
// TU DONG SINH BOI ai_training/train_autoencoder.py
// Kich thuoc mo hinh INT8: {len(tflite_bytes)} bytes ({len(tflite_bytes)/1024.0:.2f} KB)
// =====================================================================

#define AI_MODEL_TRAINED           1

#define RMS_NOISE_THRESHOLD        {rms_threshold:.6f}f
#define ANOMALY_THRESHOLD_WARNING  {t_warning:.6f}f
#define ANOMALY_THRESHOLD_DANGER   {t_danger:.6f}f
#define HEALTH_DECAY_K             {decay_k:.4f}f

alignas(16) const unsigned char g_ai_model_data[] = {{
{array_body}
}};
const size_t g_ai_model_data_len = sizeof(g_ai_model_data);
"""
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        f.write(content)
    print(f"[EXPORT] Da ghi {out_path} ({len(tflite_bytes)} bytes / {len(tflite_bytes)/1024.0:.2f} KB)")


def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))
    project_dir = os.path.dirname(script_dir)

    parser = argparse.ArgumentParser(description="Huan luyen Autoencoder INT8 cho Bridge SHM ESP32-S3")
    parser.add_argument("--normal", default=os.path.join(script_dir, "data", "normal_bridge_data.csv"), help="File CSV du lieu cau binh thuong")
    parser.add_argument("--idle", default=os.path.join(script_dir, "data", "idle_noise.csv"), help="File CSV du lieu cau dung yen (tinh RMS Gate)")
    parser.add_argument("--synthetic", action="store_true", help="Dung du lieu gia lap de test pipeline")
    parser.add_argument("--epochs", type=int, default=120, help="So epoch huan luyen toi da")
    parser.add_argument("--out-header", default=os.path.join(project_dir, "include", "ai_model_data.h"), help="Duong dan xuat file .h")
    parser.add_argument("--out-tflite", default=os.path.join(script_dir, "models", "autoencoder_int8.tflite"), help="Duong dan luu file .tflite")
    args = parser.parse_args()

    # 1. Tai du lieu
    if args.synthetic:
        print("[INFO] Dang sinh du lieu gia lap (synthetic) de test pipeline...")
        idle_z, normal_z = generate_synthetic_data()
    else:
        normal_df = pd.read_csv(args.normal)
        normal_z = normal_df["accZ"].to_numpy(dtype=np.float32)
        if os.path.exists(args.idle):
            idle_df = pd.read_csv(args.idle)
            idle_z = idle_df["accZ"].to_numpy(dtype=np.float32)
        else:
            idle_z = None

    # 2. Tinh nguong RMS Gate tu du lieu tinh
    if idle_z is not None and len(idle_z) >= FFT_SIZE:
        _, _, idle_rms = segment_signal(idle_z, rms_threshold=0.0)
        rms_threshold = float(np.percentile(idle_rms, 99) * 2.0)
    else:
        rms_threshold = 0.0080
    print(f"[DSP] Nguong RMS Gate = {rms_threshold:.5f} g")

    # 3. Trich xuat dac trung FFT va loc theo RMS Gate
    raw_windows, features, _ = segment_signal(normal_z, rms_threshold=rms_threshold)
    n_win = len(features)
    print(f"[DSP] Tong so cua so co kich thich hop le: {n_win} (feature dim = {AI_FEATURE_DIM})")
    if n_win < 50:
        raise RuntimeError("Qua it cua so hop le (< 50). Hay thu them du lieu hoac giam RMS Gate.")

    # 4. Chia Train / Val / Test theo KHOI THOI GIAN LIEN TUC (chong Data Leakage)
    n_train = int(n_win * 0.70)
    n_val = int(n_win * 0.15)
    x_train = features[:n_train]
    x_val = features[n_train : n_train + n_val]
    x_test = features[n_train + n_val :]
    w_test = raw_windows[n_train + n_val :]
    print(f"[SPLIT] Train={len(x_train)} | Val={len(x_val)} | Test={len(x_test)} (chia theo khoi thoi gian)")

    # 5. Huan luyen Dense Autoencoder
    model = build_autoencoder(AI_FEATURE_DIM)
    callbacks = [
        keras.callbacks.EarlyStopping(monitor="val_loss", patience=12, restore_best_weights=True),
        keras.callbacks.ReduceLROnPlateau(monitor="val_loss", factor=0.5, patience=5, min_lr=1e-5),
    ]
    model.fit(
        x_train, x_train,
        validation_data=(x_val, x_val),
        epochs=args.epochs,
        batch_size=32,
        shuffle=True,
        callbacks=callbacks,
        verbose=1,
    )

    # 6. Luong tu hoa INT8 va tinh nguong phan vi tren dung bo suy luan INT8
    tflite_bytes = convert_to_int8_tflite(model, x_train)
    os.makedirs(os.path.dirname(os.path.abspath(args.out_tflite)), exist_ok=True)
    with open(args.out_tflite, "wb") as f:
        f.write(tflite_bytes)
    print(f"[TFLITE] Da luu {args.out_tflite} ({len(tflite_bytes)} bytes)")

    val_mse = evaluate_tflite_int8_mse(tflite_bytes, x_val)
    test_mse = evaluate_tflite_int8_mse(tflite_bytes, x_test)

    t_warning = float(np.percentile(val_mse, 95))
    t_danger = float(max(np.percentile(val_mse, 99) * 1.5, t_warning * 2.2))
    # Chon he so decay_k sao cho tai T_danger thi Health Index ~ 40%
    decay_k = float(np.log(100.0 / 40.0) / max(t_danger - t_warning, 1e-5))

    print(f"[THRESHOLD] Val MSE: median={np.median(val_mse):.6f}, p95={t_warning:.6f}, p99={np.percentile(val_mse, 99):.6f}")
    print(f"[THRESHOLD] T_WARNING={t_warning:.6f} | T_DANGER={t_danger:.6f} | HEALTH_DECAY_K={decay_k:.2f}")
    print(f"[TEST] Test Normal False Alarm Rate (> T_WARNING): {np.mean(test_mse > t_warning) * 100:.2f}%")

    # 7. Xuat file header C++ cho ESP32-S3
    export_cpp_header(args.out_header, tflite_bytes, rms_threshold, t_warning, t_danger, decay_k)

    # 8. Xuat 3 golden vectors de kiem chuan khop 100% Python <-> C++
    golden = []
    for i in range(min(3, len(x_test))):
        golden.append({
            "index": i,
            "raw_window_z": [round(float(v), 6) for v in w_test[i]],
            "expected_spectrum_norm": [round(float(v), 6) for v in x_test[i]],
            "expected_int8_mse": round(float(test_mse[i]), 6),
        })
    golden_path = os.path.join(script_dir, "golden_vectors.json")
    with open(golden_path, "w", encoding="utf-8") as f:
        json.dump(golden, f, indent=2)
    print(f"[EXPORT] Da luu {golden_path} (3 cua so kiem chuan Python <-> C++).")


if __name__ == "__main__":
    main()
