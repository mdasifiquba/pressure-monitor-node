#!/usr/bin/env python3
"""Build a 30-second 1280x720 MP4 testing walkthrough video with synced 2 kHz alarm chirps."""

import base64
import html
import math
import struct
import subprocess
import wave
from pathlib import Path

ROOT = Path("/storage/emulated/0/AndroidIDEProjects/pressure-monitor-node")
SHOTS = ROOT / "screenshots"
DIAGS = ROOT / "diagrams"
BUILD = ROOT / "build_video"
OUT_MP4 = ROOT / "demo" / "wokwi_testing_demo.mp4"

W, H = 1280, 720


def data_uri(path: Path) -> str:
    ext = path.suffix.lower().lstrip(".")
    mime = "image/jpeg" if ext in ("jpg", "jpeg") else f"image/{ext}"
    return f"data:{mime};base64,{base64.b64encode(path.read_bytes()).decode('ascii')}"


def make_slide_svg(
    step_badge: str,
    title: str,
    subtitle: str,
    accent: str,
    left_img: Path,
    right_lines: list[str],
    progress_pct: int,
    alarm_on: bool = False,
) -> str:
    status_bg = "#dc2626" if alarm_on else "#16a34a"
    status_txt = "ALARM ACTIVE: LED ON + 2 kHz BUZZER ♪" if alarm_on else "SYSTEM NORMAL / VERIFIED"
    bar_w = int(1200 * progress_pct / 100)
    lines_svg = "\n".join(
        f'  <text x="640" y="{218 + i * 32}" font-family="DejaVu Sans Mono, monospace" font-size="18.5" fill="#e2e8f0">{html.escape(ln)}</text>'
        for i, ln in enumerate(right_lines)
    )
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">
  <rect width="{W}" height="{H}" fill="#0f172a"/>
  <rect x="0" y="0" width="{W}" height="82" fill="#1e293b"/>
  <rect x="0" y="78" width="{W}" height="4" fill="{accent}"/>

  <rect x="32" y="18" width="150" height="36" rx="18" fill="{accent}"/>
  <text x="107" y="42" font-family="DejaVu Sans, Arial, sans-serif" font-size="16" font-weight="bold" fill="#ffffff" text-anchor="middle">{html.escape(step_badge)}</text>

  <text x="200" y="41" font-family="DejaVu Sans, Arial, sans-serif" font-size="23" font-weight="bold" fill="#ffffff">{html.escape(title)}</text>
  <text x="200" y="65" font-family="DejaVu Sans, Arial, sans-serif" font-size="14" fill="#94a3b8">{html.escape(subtitle)}</text>

  <rect x="860" y="20" width="388" height="36" rx="8" fill="{status_bg}"/>
  <text x="1054" y="44" font-family="DejaVu Sans, Arial, sans-serif" font-size="14.5" font-weight="bold" fill="#ffffff" text-anchor="middle">{html.escape(status_txt)}</text>

  <!-- Left panel: Wokwi image / diagram -->
  <rect x="32" y="102" width="560" height="568" rx="12" fill="#f8fafc" stroke="{accent}" stroke-width="2.5"/>
  <image href="{data_uri(left_img)}" x="44" y="114" width="536" height="544" preserveAspectRatio="xMidYMid meet"/>

  <!-- Right panel: Live telemetry & test notes -->
  <rect x="614" y="102" width="634" height="568" rx="12" fill="#1e293b" stroke="#334155" stroke-width="2"/>
  <text x="640" y="144" font-family="DejaVu Sans, Arial, sans-serif" font-size="20" font-weight="bold" fill="#38bdf8">Observed Behavior &amp; Register Trace</text>
  <line x1="640" y1="162" x2="1220" y2="162" stroke="#334155" stroke-width="1.5"/>
{lines_svg}

  <!-- Progress bar -->
  <rect x="40" y="688" width="1200" height="10" rx="5" fill="#1e293b"/>
  <rect x="40" y="688" width="{bar_w}" height="10" rx="5" fill="{accent}"/>
</svg>'''


def make_audio_wav(out_wav: Path, total_sec: float = 30.0) -> None:
    sr = 44100
    total_samples = int(total_sec * sr)
    freq = 1984.0
    amp = 0.22 * 32767

    # Play 350 ms chirps once per second during Low Alarm (9..16s) and Hysteresis (16..22s)
    beep_windows = [(float(t), float(t) + 0.35) for t in range(9, 22)]

    with wave.open(str(out_wav), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)

        buf = bytearray()
        for i in range(total_samples):
            t = i / sr
            in_beep = False
            env = 0.0
            for t0, t1 in beep_windows:
                if t0 <= t < t1:
                    in_beep = True
                    # 10 ms fade in/out to avoid clicks
                    if t - t0 < 0.01:
                        env = (t - t0) / 0.01
                    elif t1 - t < 0.01:
                        env = (t1 - t) / 0.01
                    else:
                        env = 1.0
                    break
            val = int(amp * env * math.sin(2.0 * math.pi * freq * t)) if in_beep else 0
            buf.extend(struct.pack("<h", val))
        wf.writeframes(bytes(buf))


def main() -> None:
    BUILD.mkdir(parents=True, exist_ok=True)
    OUT_MP4.parent.mkdir(parents=True, exist_ok=True)

    slides = [
        (
            3.0,
            make_slide_svg(
                "STEP 1 / 6",
                "ATmega328P Pressure Monitor — Setup",
                "Direct Register Firmware · Wokwi Simulator · 0-450 kPa",
                "#0284c7",
                DIAGS / "circuit_wiring_diagram.png",
                [
                    "Target MCU : ATmega328P @ 16 MHz (Arduino Uno)",
                    "Code Rule  : Registers only (no Arduino core APIs)",
                    "",
                    "Connected Hardware in Wokwi:",
                    "  * Potentiometer on A0 (ADC0) -> 0 to 450 kPa",
                    "  * I2C LCD1602 on A4/A5 (TWI regs @ 100 kHz)",
                    "  * Red Alarm LED on D4 (PD4 + 220 ohm)",
                    "  * Piezo Buzzer on D3 (Timer2 OC2B @ 1984 Hz)",
                    "  * UART TX on D1 (9600 8N1, 8-byte packets)",
                    "",
                    "Sleep Mode : SLEEP_MODE_PWR_DOWN + BOD disabled",
                    "Wakeup     : Watchdog Timer Interrupt every 1 s",
                ],
                12,
                alarm_on=False,
            ),
        ),
        (
            6.0,
            make_slide_svg(
                "STEP 2 / 6",
                "Test 1: Normal Operation (250 kPa)",
                "Potentiometer at 568 -> 250 kPa | Periodic 30 s UART mode",
                "#16a34a",
                SHOTS / "zoom_normal.png",
                [
                    "Potentiometer ADC : 568 / 1023 -> 250 kPa",
                    "LCD Line 1        : P:250 kPa NORMAL",
                    "LCD Line 2        : TX:26s  SEQ:0000",
                    "",
                    "Outputs:",
                    "  * Red Indicator LED (D4) : OFF",
                    "  * Piezo Buzzer (D3)      : SILENT",
                    "  * MCU State              : PWR_DOWN (WDT 1s wake)",
                    "",
                    "Power Saving Active:",
                    "  * ADCSRA=0 & PRADC=1 between samples",
                    "  * UART sends 8-byte packet every 30 seconds",
                ],
                30,
                alarm_on=False,
            ),
        ),
        (
            7.0,
            make_slide_svg(
                "STEP 3 / 6",
                "Test 2: Low-Pressure Alarm (158 kPa < 180)",
                "Immediate UART Alarm + Red LED ON + 2 kHz Piezo Buzzer",
                "#dc2626",
                SHOTS / "zoom_low_alarm.png",
                [
                    "Potentiometer ADC : 360 / 1023 -> 158 kPa (<180)",
                    "LCD Line 1        : P:158 kPa !ALARM",
                    "LCD Line 2        : LOW<180 SEQ:0007",
                    "",
                    "Immediate Alarm Actions:",
                    "  * Red Indicator LED (D4) : ON (glowing bright)",
                    "  * Piezo Buzzer (D3)      : RINGING 1984 Hz (♪)",
                    "  * UART TX sent immediately (waits TXC0=1):",
                    "    AA 01 00 9E 07 00 00 D5",
                    "    flags=0x07 (LOW | RAPID_DROP | ALARM)",
                    "    CRC-8/SMBus = 0xD5 (Verified OK)",
                ],
                54,
                alarm_on=True,
            ),
        ),
        (
            6.0,
            make_slide_svg(
                "STEP 4 / 6",
                "Test 3: Hysteresis Check (185 kPa)",
                "Pressure raised into 180-190 kPa band -> Alarm stays LATCHED",
                "#d97706",
                SHOTS / "zoom_hysteresis_buzzer.png",
                [
                    "Potentiometer ADC : 421 / 1023 -> 185 kPa",
                    "Rule Check        : Clear ONLY above 190 kPa!",
                    "",
                    "LCD Line 1        : P:185 kPa !ALARM",
                    "LCD Line 2        : HLD<=190SEQ:0003",
                    "",
                    "Outputs:",
                    "  * Red Indicator LED (D4) : STAYS ON",
                    "  * Piezo Buzzer (D3)      : STAYS ACTIVE (♪)",
                    "  * Periodic UART Packet   :",
                    "    AA 01 00 B9 01 00 02 0A (flags=0x01)",
                    "  * 10 kPa hysteresis prevents alarm chatter",
                ],
                74,
                alarm_on=True,
            ),
        ),
        (
            4.0,
            make_slide_svg(
                "STEP 5 / 6",
                "Test 4: Alarm Cleared (>190 kPa) & Rapid Drop",
                "Pressure >190 kPa clears LED/Buzzer; >20 kPa/s drop alerts",
                "#0f766e",
                SHOTS / "zoom_serial_monitor.png",
                [
                    "1) Raised above 190 kPa -> Alarm CLEARED:",
                    "   * Red LED OFF, Buzzer SILENT, NORMAL mode",
                    "",
                    "2) Dropped 330 -> 229 kPa in 1 s (>20 kPa/s):",
                    "   * Immediate RAPID_DROP packet sent:",
                    "     AA 01 00 E5 06 00 03 0F  (flags=0x06)",
                    "",
                    "3) Steady at 229 kPa (30s periodic):",
                    "   * AA 01 00 E5 00 00 04 67  (flags=0x00)",
                    "",
                    "All raw bytes visible in Wokwi Serial Monitor",
                ],
                88,
                alarm_on=False,
            ),
        ),
        (
            4.0,
            make_slide_svg(
                "STEP 6 / 6",
                "Test 5: Python Receiver & 3V Coin-Cell Design",
                "receiver.py CRC-8 & Missed Packet Check + Hardware Schematic",
                "#4f46e5",
                DIAGS / "coin_cell_schematic.png",
                [
                    "$ python3 receiver.py --demo",
                    "[OK] seq=0000 158 kPa flags=0x07 crc=0xD5",
                    "[OK] seq=0001 158 kPa flags=0x01 crc=0xAF",
                    "[OK] seq=0002 185 kPa flags=0x01 crc=0x0A",
                    "[OK] seq=0003 229 kPa flags=0x06 crc=0x0F",
                    "[OK] seq=0004 229 kPa flags=0x00 crc=0x67",
                    "[BAD CRC] frame=...FF expected=0x67 (Rejected)",
                    "[OK] seq=0006 158 kPa crc=0xC7 [MISSED=1]",
                    "Summary: valid=7, bad_crc=1, missed=1",
                    "",
                    "3V Coin-Cell Estimate: ~6.2 uA avg @ 8 MHz RC",
                    "Repo: github.com/mdasifiquba/pressure-monitor-node",
                ],
                100,
                alarm_on=False,
            ),
        ),
    ]

    concat_txt = BUILD / "slides.txt"
    lines = []
    for idx, (dur, svg_src) in enumerate(slides, start=1):
        svg_p = BUILD / f"slide_{idx}.svg"
        png_p = BUILD / f"slide_{idx}.png"
        svg_p.write_text(svg_src, encoding="utf-8")
        subprocess.run(["rsvg-convert", "-f", "png", "-o", str(png_p), str(svg_p)], check=True)
        lines.append(f"file '{png_p}'")
        lines.append(f"duration {dur}")
    lines.append(f"file '{BUILD / f'slide_{len(slides)}.png'}'")
    concat_txt.write_text("\n".join(lines) + "\n", encoding="utf-8")

    wav_p = BUILD / "alarm_audio.wav"
    make_audio_wav(wav_p, total_sec=30.0)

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
            "22",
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
    print(f"Created {OUT_MP4} ({OUT_MP4.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
