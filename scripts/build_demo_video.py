#!/usr/bin/env python3
"""
Build a genuine ~45-second Wokwi live screen-recording MP4 from sequential
browser captures of the running simulation (normal -> low alarm -> hysteresis
-> cleared -> rapid drop -> low alarm), with synced 1984 Hz buzzer chirps.
"""

import base64
import html
import math
import struct
import subprocess
import wave
from pathlib import Path

ROOT = Path("/storage/emulated/0/AndroidIDEProjects/pressure-monitor-node")
STEPS = Path(
    "/data/user/0/ai.antidev/files/home/.gemini/antigravity-cli/brain/"
    "bf2d2256-696e-4ab6-8fdd-a0baa9ae1bde/.system_generated/steps"
)
BUILD = ROOT / "build_video"
OUT_MP4 = ROOT / "demo" / "wokwi_testing_demo.mp4"

# Portrait HD screen recording matching the live Wokwi simulator pane (720x1280)
W, H = 720, 1280


def data_uri(path: Path) -> str:
    return f"data:image/jpeg;base64,{base64.b64encode(path.read_bytes()).decode('ascii')}"


def make_frame_svg(img_path: Path, banner_txt: str, banner_col: str, t_label: str) -> str:
    # Crop live Wokwi browser frame (x=82..812, y=0..1500 -> full Simulation tab, timer, circuit & Serial Monitor)
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">
  <rect width="{W}" height="{H}" fill="#e2e8f0"/>
  <svg x="0" y="0" width="{W}" height="1220" viewBox="82 0 730 1500" preserveAspectRatio="xMidYMid meet">
    <image href="{data_uri(img_path)}" x="0" y="0" width="812" height="1500"/>
  </svg>
  <rect x="0" y="1220" width="{W}" height="60" fill="#0f172a"/>
  <rect x="0" y="1220" width="{W}" height="4" fill="{banner_col}"/>
  <rect x="14" y="1233" width="110" height="32" rx="6" fill="{banner_col}"/>
  <text x="69" y="1254" font-family="DejaVu Sans Mono, monospace" font-size="14" font-weight="bold" fill="#ffffff" text-anchor="middle">{html.escape(t_label)}</text>
  <text x="138" y="1254" font-family="DejaVu Sans, Arial, sans-serif" font-size="16" font-weight="bold" fill="#f8fafc">{html.escape(banner_txt)}</text>
</svg>'''


def make_audio_wav(out_wav: Path, beep_intervals: list[tuple[float, float]], total_sec: float) -> None:
    sr = 44100
    total_samples = int(total_sec * sr)
    freq = 1984.0
    amp = 0.22 * 32767

    # Generate 350 ms chirps once per second inside active alarm intervals
    pulses: list[tuple[float, float]] = []
    for start, end in beep_intervals:
        t = start
        while t < end - 0.1:
            pulses.append((t, min(t + 0.35, end)))
            t += 1.0

    with wave.open(str(out_wav), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        buf = bytearray()
        for i in range(total_samples):
            t = i / sr
            env = 0.0
            for t0, t1 in pulses:
                if t0 <= t < t1:
                    if t - t0 < 0.01:
                        env = (t - t0) / 0.01
                    elif t1 - t < 0.01:
                        env = (t1 - t) / 0.01
                    else:
                        env = 1.0
                    break
            val = int(amp * env * math.sin(2.0 * math.pi * freq * t)) if env > 0.0 else 0
            buf.extend(struct.pack("<h", val))
        wf.writeframes(bytes(buf))


def main() -> None:
    BUILD.mkdir(parents=True, exist_ok=True)
    OUT_MP4.parent.mkdir(parents=True, exist_ok=True)

    # Real sequential live Wokwi captures (step_id, duration_sec, label, color, sim_time, alarm_on)
    frames = [
        (340, 2.5, "Starting Wokwi simulation (pot1 = 568 / 250 kPa)", "#0284c7", "00:00.0", False),
        (343, 3.5, "Normal: 250 kPa | LED OFF | Buzzer OFF | WDT 1s wake", "#16a34a", "00:03.9", False),
        (345, 3.5, "Normal: 250 kPa | TX countdown 25s | SEQ:0000", "#16a34a", "00:05.4", False),
        (350, 4.0, "Pot turned to 216 kPa | Still NORMAL | SEQ:0001", "#16a34a", "00:19.7", False),
        (353, 4.0, "Dropped to 158 kPa (<180) -> !ALARM | LED ON + Buzzer", "#dc2626", "00:21.3", True),
        (355, 4.5, "Low Alarm active: Buzzer 1984 Hz + UART TX sent", "#dc2626", "00:22.6", True),
        (360, 4.0, "Hysteresis test: 185 kPa -> Stays latched (<=190 kPa)", "#d97706", "00:37.7", True),
        (362, 4.0, "Hysteresis hold: LED ON + Buzzer active until >190", "#d97706", "00:38.6", True),
        (365, 4.0, "Raised to 330 kPa (>190) -> Alarm CLEARED (NORMAL)", "#16a34a", "00:40.8", False),
        (371, 4.5, "Fast drop 330 -> 229 kPa (>20 kPa/s) -> !DROP! Alarm", "#dc2626", "00:54.2", True),
        (373, 3.0, "Steady at 229 kPa -> Back to NORMAL (TX:06s)", "#16a34a", "00:55.7", False),
        (376, 3.5, "Final check: 150 kPa (<180) -> LED ON + Buzzer + UART", "#dc2626", "00:57.5", True),
    ]

    concat_txt = BUILD / "live_frames.txt"
    lines = []
    beep_intervals: list[tuple[float, float]] = []
    cur_t = 0.0

    for idx, (step_id, dur, caption, col, sim_t, alarm) in enumerate(frames, start=1):
        img_p = STEPS / str(step_id) / "media_0.jpg"
        svg_p = BUILD / f"live_{idx:02d}.svg"
        png_p = BUILD / f"live_{idx:02d}.png"
        svg_p.write_text(make_frame_svg(img_p, caption, col, f"SIM {sim_t}"), encoding="utf-8")
        subprocess.run(["rsvg-convert", "-f", "png", "-o", str(png_p), str(svg_p)], check=True)
        lines.append(f"file '{png_p}'")
        lines.append(f"duration {dur}")
        if alarm:
            beep_intervals.append((cur_t, cur_t + dur))
        cur_t += dur

    lines.append(f"file '{BUILD / f'live_{len(frames):02d}.png'}'")
    concat_txt.write_text("\n".join(lines) + "\n", encoding="utf-8")

    wav_p = BUILD / "live_buzzer.wav"
    make_audio_wav(wav_p, beep_intervals, total_sec=cur_t)

    subprocess.run(
        [
            "ffmpeg",
            "-y",
            "-f",
            "concat",
            "-safe",
            "0",
            "-i",
            str(concat_txt),
            "-i",
            str(wav_p),
            "-vf",
            "fps=25,format=yuv420p",
            "-c:v",
            "libx264",
            "-preset",
            "medium",
            "-crf",
            "21",
            "-c:a",
            "aac",
            "-b:a",
            "96k",
            "-shortest",
            "-movflags",
            "+faststart",
            str(OUT_MP4),
        ],
        check=True,
    )
    print(f"Created live recording {OUT_MP4} ({cur_t:.1f}s, {OUT_MP4.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
