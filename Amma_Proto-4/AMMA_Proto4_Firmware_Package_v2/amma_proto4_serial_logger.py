#!/usr/bin/env python3
"""AMMA Prototype 4 serial CSV recorder. Install: python -m pip install pyserial"""
import argparse, csv, re, sys, time
from datetime import datetime
from pathlib import Path
import serial
from serial.tools import list_ports

HEADER = [
"time_ms","sample_interval_us","missed_periods","piezo_left_counts","piezo_right_counts",
"acc_x_m_s2","acc_y_m_s2","acc_z_m_s2","gyro_x_rad_s","gyro_y_rad_s","gyro_z_rad_s",
"activity_code","maternal_motion_flag","left_event_flag","right_event_flag",
"combined_event_flag","event_count","test_mode"
]
ROW = re.compile(r"^-?\d+(?:\.\d+)?(?:,-?\d+(?:\.\d+)?){17}$")

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--port", required=True, help="ESP32 COM port, e.g. COM5")
    ap.add_argument("--baud", type=int, default=460800)
    ap.add_argument("--outdir", default="amma_proto4_csv")
    args=ap.parse_args()
    out=Path(args.outdir); out.mkdir(parents=True,exist_ok=True)
    name=out/f"AMMA_P4_{datetime.now().strftime('%Y%m%d_%H%M%S')}.csv"
    print("Ports:")
    for p in list_ports.comports(): print(f" {p.device}: {p.description}")
    print(f"Recording serial stream from {args.port} at {args.baud}; output {name}")
    try:
        with serial.Serial(args.port,args.baud,timeout=1) as ser, name.open("w",newline="",encoding="utf-8") as f:
            w=csv.writer(f); wrote_header=False; rows=0; last=time.monotonic()
            print("Start balloon test: send 'b' in Serial Monitor; 'n' for normal. Close Serial Monitor before using this script.")
            while True:
                line=ser.readline().decode("utf-8",errors="replace").strip()
                if not line: continue
                if line.startswith("#"):
                    print(line)
                    continue
                if line.startswith("time_ms,"):
                    w.writerow(HEADER); f.flush(); wrote_header=True
                    continue
                if wrote_header and ROW.fullmatch(line):
                    vals=line.split(",")
                    if len(vals)==18:
                        w.writerow(vals); rows+=1
                if time.monotonic()-last>=5:
                    print(f"Rows captured: {rows}"); f.flush(); last=time.monotonic()
    except serial.SerialException as e:
        print("Serial error:",e); sys.exit(1)

if __name__=="__main__": main()
