#!/usr/bin/env python3
"""
Giai doan 4: Danh gia dinh luong KPI cho bao cao do an (ROC-AUC, Precision, Recall,
F1-Score, False Alarm Rate) giua du lieu cau binh thuong va cac kich ban hu hong.

Vi du chay:
  python evaluate_faults.py \
      --model models/autoencoder_int8.tflite \
      --normal data/normal_test.csv \
      --fault data/fault_loose_bolt.csv \
      --rms-threshold 0.008 \
      --t-warning 0.015
"""

import argparse
import numpy as np
import pandas as pd
from sklearn.metrics import f1_score, precision_score, recall_score, roc_auc_score
from train_autoencoder import evaluate_tflite_int8_mse, segment_signal


def main():
    parser = argparse.ArgumentParser(description="Danh gia KPI phat hien hu hong cau (Bridge SHM)")
    parser.add_argument("--model", default="models/autoencoder_int8.tflite", help="File .tflite INT8")
    parser.add_argument("--normal", required=True, help="CSV du lieu kiem thu binh thuong")
    parser.add_argument("--fault", required=True, help="CSV du lieu kich ban loi (long oc / lech tam / vet khia)")
    parser.add_argument("--rms-threshold", type=float, default=0.008, help="Nguong RMS Gate")
    parser.add_argument("--t-warning", type=float, required=True, help="Nguong canh bao T_WARNING")
    args = parser.parse_args()

    with open(args.model, "rb") as f:
        tflite_bytes = f.read()

    normal_z = pd.read_csv(args.normal)["accZ"].to_numpy(dtype=np.float32)
    fault_z = pd.read_csv(args.fault)["accZ"].to_numpy(dtype=np.float32)

    _, x_norm, _ = segment_signal(normal_z, args.rms_threshold)
    _, x_fault, _ = segment_signal(fault_z, args.rms_threshold)

    mse_norm = evaluate_tflite_int8_mse(tflite_bytes, x_norm)
    mse_fault = evaluate_tflite_int8_mse(tflite_bytes, x_fault)

    y_true = np.concatenate([np.zeros(len(mse_norm)), np.ones(len(mse_fault))])
    y_scores = np.concatenate([mse_norm, mse_fault])
    y_pred = (y_scores >= args.t_warning).astype(int)

    auc = roc_auc_score(y_true, y_scores)
    prec = precision_score(y_true, y_pred, zero_division=0)
    rec = recall_score(y_true, y_pred, zero_division=0)
    f1 = f1_score(y_true, y_pred, zero_division=0)
    far = float(np.mean(mse_norm >= args.t_warning)) * 100.0
    det_rate = float(np.mean(mse_fault >= args.t_warning)) * 100.0

    print("\n================ KET QUA DANH GIA KPI ================")
    print(f"So cua so Normal : {len(mse_norm)} | MSE trung vi = {np.median(mse_norm):.6f}")
    print(f"So cua so Fault  : {len(mse_fault)} | MSE trung vi = {np.median(mse_fault):.6f}")
    print(f"ROC-AUC          : {auc:.4f}")
    print(f"Precision        : {prec:.4f}")
    print(f"Recall           : {rec:.4f}")
    print(f"F1-Score         : {f1:.4f}")
    print(f"False Alarm Rate : {far:.2f}% (tren tap binh thuong)")
    print(f"Detection Rate   : {det_rate:.2f}% (tren tap hu hong)")
    print("======================================================")


if __name__ == "__main__":
    main()
