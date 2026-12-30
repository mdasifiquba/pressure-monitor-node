#!/usr/bin/env python3
"""Generate zoomed Wokwi circuit crops and individual per-question diagrams."""

import base64
import subprocess
from pathlib import Path

ROOT = Path("/storage/emulated/0/AndroidIDEProjects/pressure-monitor-node")
SHOTS = ROOT / "screenshots"
DIAGS = ROOT / "diagrams"
TMP = ROOT / "build_pdf"


def data_uri(path: Path) -> str:
    ext = path.suffix.lower().lstrip(".")
    mime = "image/jpeg" if ext in ("jpg", "jpeg") else f"image/{ext}"
    return f"data:{mime};base64,{base64.b64encode(path.read_bytes()).decode('ascii')}"


def render_svg(svg_text: str, out_png: Path) -> None:
    TMP.mkdir(parents=True, exist_ok=True)
    tmp_svg = TMP / (out_png.stem + ".svg")
    tmp_svg.write_text(svg_text, encoding="utf-8")
    subprocess.run(
        ["rsvg-convert", "-f", "png", "-o", str(out_png), str(tmp_svg)],
        check=True,
    )


def make_zoom_crops() -> None:
    # Wokwi screenshots are 812x1500. Potentiometer+LCD+Uno+Buzzer+LED sit in x=425..807, y=525..940.
    crops = [
        ("wokwi_normal.jpg", "zoom_normal.png", 425, 525, 382, 415, 764, 830),
        ("wokwi_low_alarm.jpg", "zoom_low_alarm.png", 425, 525, 382, 415, 764, 830),
        ("wokwi_hysteresis_buzzer.jpg", "zoom_hysteresis_buzzer.png", 425, 525, 382, 415, 764, 830),
        # Focused Serial Monitor + Circuit bottom view
        ("wokwi_low_alarm.jpg", "zoom_serial_monitor.png", 408, 525, 404, 955, 640, 1512),
    ]
    for src_name, dst_name, vx, vy, vw, vh, ow, oh in crops:
        uri = data_uri(SHOTS / src_name)
        svg = (
            f'<svg xmlns="http://www.w3.org/2000/svg" width="{ow}" height="{oh}" '
            f'viewBox="{vx} {vy} {vw} {vh}">\n'
            f'  <image href="{uri}" x="0" y="0" width="812" height="1500"/>\n'
            f'</svg>\n'
        )
        render_svg(svg, SHOTS / dst_name)


def make_question_diagrams() -> None:
    q1 = '''<svg xmlns="http://www.w3.org/2000/svg" width="760" height="240" viewBox="0 0 760 240">
  <rect width="760" height="240" fill="#f8fafc" rx="8" stroke="#cbd5e1"/>
  <text x="24" y="30" font-family="DejaVu Sans, Arial, sans-serif" font-size="14" font-weight="bold" fill="#0f172a">Q1: 1-Second Current Profile on a 220 mAh Cell</text>
  <line x1="60" y1="160" x2="710" y2="160" stroke="#64748b" stroke-width="1.5"/>
  <line x1="60" y1="55" x2="60" y2="160" stroke="#64748b" stroke-width="1.5"/>
  <polyline points="60,155 95,155 95,75 145,75 145,155 660,155 660,75 695,75" fill="none" stroke="#dc2626" stroke-width="3"/>
  <text x="120" y="65" font-family="DejaVu Sans Mono, monospace" font-size="11.5" font-weight="bold" fill="#dc2626" text-anchor="middle">8 mA for 5 ms</text>
  <text x="405" y="143" font-family="DejaVu Sans, Arial, sans-serif" font-size="12" font-weight="bold" fill="#15803d" text-anchor="middle">5 uA sleep for 995 ms (1.000 s total period)</text>
  <text x="678" y="65" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#475569" text-anchor="middle">Next 1s wake</text>
  <text x="380" y="192" font-family="DejaVu Sans Mono, monospace" font-size="12" fill="#0f172a" text-anchor="middle">I_avg = (8000 uA * 0.005 s + 5 uA * 0.995 s) / 1 s = 44.975 uA</text>
  <text x="380" y="216" font-family="DejaVu Sans, Arial, sans-serif" font-size="12.5" font-weight="bold" fill="#0369a1" text-anchor="middle">Ideal Battery Life = 220 mAh / 0.044975 mA = 4891.6 hrs (about 203.8 days)</text>
</svg>'''
    render_svg(q1, DIAGS / "q1_duty_cycle.png")

    q2 = '''<svg xmlns="http://www.w3.org/2000/svg" width="760" height="250" viewBox="0 0 760 250">
  <rect width="760" height="250" fill="#f8fafc" rx="8" stroke="#cbd5e1"/>
  <text x="24" y="30" font-family="DejaVu Sans, Arial, sans-serif" font-size="14" font-weight="bold" fill="#0f172a">Q2: Torn 16-Bit Read on an 8-Bit MCU vs Atomic Copy Fix</text>
  <rect x="24" y="48" width="345" height="178" rx="6" fill="#fef2f2" stroke="#dc2626" stroke-width="1.5"/>
  <text x="196" y="70" font-family="DejaVu Sans, Arial, sans-serif" font-size="12.5" font-weight="bold" fill="#b91c1c" text-anchor="middle">Problem: ISR Interrupts Mid-Read</text>
  <text x="40" y="96" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#0f172a">1. main() reads low byte  -&gt; 0xFF</text>
  <text x="40" y="120" font-family="DejaVu Sans Mono, monospace" font-size="11" font-weight="bold" fill="#dc2626">2. ISR fires! val: 0x00FF -&gt; 0x0100</text>
  <text x="40" y="144" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#0f172a">3. main() reads high byte -&gt; 0x01</text>
  <text x="196" y="178" font-family="DejaVu Sans Mono, monospace" font-size="12" font-weight="bold" fill="#b91c1c" text-anchor="middle">Result in main(): 0x01FF (Wrong!)</text>
  <text x="196" y="204" font-family="DejaVu Sans, Arial, sans-serif" font-size="10.5" fill="#475569" text-anchor="middle">Also without volatile, compiler may cache old value</text>

  <rect x="390" y="48" width="345" height="178" rx="6" fill="#f0fdf4" stroke="#16a34a" stroke-width="1.5"/>
  <text x="562" y="70" font-family="DejaVu Sans, Arial, sans-serif" font-size="12.5" font-weight="bold" fill="#15803d" text-anchor="middle">Fix: volatile + Disable Interrupts</text>
  <text x="406" y="100" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#0f172a">volatile uint16_t isr_val;</text>
  <text x="406" y="126" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#15803d">ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {</text>
  <text x="406" y="148" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#0f172a">    safe_copy = isr_val;</text>
  <text x="406" y="170" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#15803d">}</text>
  <text x="562" y="204" font-family="DejaVu Sans, Arial, sans-serif" font-size="10.5" fill="#334155" text-anchor="middle">Both bytes read together safely, then IRQ restored</text>
</svg>'''
    render_svg(q2, DIAGS / "q2_atomic_read.png")

    q3 = '''<svg xmlns="http://www.w3.org/2000/svg" width="760" height="230" viewBox="0 0 760 230">
  <rect width="760" height="230" fill="#f8fafc" rx="8" stroke="#cbd5e1"/>
  <text x="24" y="30" font-family="DejaVu Sans, Arial, sans-serif" font-size="14" font-weight="bold" fill="#0f172a">Q3: Permanent 10k + 10k Battery Divider vs Switched Divider</text>
  <rect x="24" y="48" width="340" height="160" rx="6" fill="#fef2f2" stroke="#dc2626" stroke-width="1.5"/>
  <text x="194" y="70" font-family="DejaVu Sans, Arial, sans-serif" font-size="12.5" font-weight="bold" fill="#b91c1c" text-anchor="middle">Bad: Connected Directly Across 3.7 V</text>
  <text x="194" y="102" font-family="DejaVu Sans Mono, monospace" font-size="11.5" fill="#0f172a" text-anchor="middle">3.7V ──[ 10 kΩ ]──┬──[ 10 kΩ ]── GND</text>
  <text x="194" y="124" font-family="DejaVu Sans Mono, monospace" font-size="11.5" fill="#0f172a" text-anchor="middle">                  └──&gt; ADC Pin</text>
  <text x="194" y="156" font-family="DejaVu Sans, Arial, sans-serif" font-size="12" font-weight="bold" fill="#dc2626" text-anchor="middle">Constant Drain = 3.7V / 20k = 185 uA!</text>
  <text x="194" y="182" font-family="DejaVu Sans, Arial, sans-serif" font-size="10.5" fill="#475569" text-anchor="middle">Wastes ~1.62 Ah/year even while MCU sleeps</text>

  <rect x="394" y="48" width="342" height="160" rx="6" fill="#f0fdf4" stroke="#16a34a" stroke-width="1.5"/>
  <text x="565" y="70" font-family="DejaVu Sans, Arial, sans-serif" font-size="12.5" font-weight="bold" fill="#15803d" text-anchor="middle">Better: High-Side MOSFET Switch</text>
  <text x="565" y="102" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#0f172a" text-anchor="middle">3.7V ──[P-MOSFET]──[10k]──┬──[10k]── GND</text>
  <text x="565" y="124" font-family="DejaVu Sans Mono, monospace" font-size="11" fill="#0f172a" text-anchor="middle">GPIO turns ON ~0.5 ms   └──&gt; ADC</text>
  <text x="565" y="156" font-family="DejaVu Sans, Arial, sans-serif" font-size="12" font-weight="bold" fill="#15803d" text-anchor="middle">0 uA Sleep Drain (or 1M + 1M + 100nF)</text>
  <text x="565" y="182" font-family="DejaVu Sans, Arial, sans-serif" font-size="10.5" fill="#475569" text-anchor="middle">Avoid direct GPIO pin if V_bat (3.7V) &gt; V_CC (3.0V)</text>
</svg>'''
    render_svg(q3, DIAGS / "q3_battery_divider.png")

    q4 = '''<svg xmlns="http://www.w3.org/2000/svg" width="760" height="240" viewBox="0 0 760 240">
  <rect width="760" height="240" fill="#f8fafc" rx="8" stroke="#cbd5e1"/>
  <text x="24" y="30" font-family="DejaVu Sans, Arial, sans-serif" font-size="14" font-weight="bold" fill="#0f172a">Q4: Why I2C Needs Pull-Up Resistors (Open-Drain Bus)</text>
  <line x1="60" y1="68" x2="360" y2="68" stroke="#dc2626" stroke-width="2.5"/>
  <text x="30" y="72" font-family="DejaVu Sans Mono, monospace" font-size="11" font-weight="bold" fill="#dc2626">VCC</text>
  <rect x="135" y="78" width="32" height="36" fill="#fde68a" stroke="#b45309" stroke-width="1.5"/>
  <text x="151" y="100" font-family="DejaVu Sans Mono, monospace" font-size="10.5" fill="#78350f" text-anchor="middle">Rp</text>
  <rect x="245" y="78" width="32" height="36" fill="#fde68a" stroke="#b45309" stroke-width="1.5"/>
  <text x="261" y="100" font-family="DejaVu Sans Mono, monospace" font-size="10.5" fill="#78350f" text-anchor="middle">Rp</text>
  <line x1="151" y1="68" x2="151" y2="78" stroke="#1e293b" stroke-width="2"/>
  <line x1="261" y1="68" x2="261" y2="78" stroke="#1e293b" stroke-width="2"/>
  <line x1="60" y1="132" x2="360" y2="132" stroke="#2563eb" stroke-width="2.5"/>
  <line x1="60" y1="164" x2="360" y2="164" stroke="#ea580c" stroke-width="2.5"/>
  <line x1="151" y1="114" x2="151" y2="132" stroke="#2563eb" stroke-width="2"/>
  <line x1="261" y1="114" x2="261" y2="164" stroke="#ea580c" stroke-width="2"/>
  <text x="372" y="136" font-family="DejaVu Sans Mono, monospace" font-size="11.5" font-weight="bold" fill="#2563eb">SDA (Pulls LOW only)</text>
  <text x="372" y="168" font-family="DejaVu Sans Mono, monospace" font-size="11.5" font-weight="bold" fill="#ea580c">SCL (Pulls LOW only)</text>
  <text x="60" y="198" font-family="DejaVu Sans, Arial, sans-serif" font-size="11" fill="#0f172a">• Rp too LARGE (e.g. 100k): Slow RC rise edge -&gt; missed bits / NACK errors</text>
  <text x="60" y="218" font-family="DejaVu Sans, Arial, sans-serif" font-size="11" fill="#0f172a">• Rp too SMALL (e.g. 330R): Wastes power &amp; exceeds 3 mA sink -&gt; cannot pull below 0.4V</text>
</svg>'''
    render_svg(q4, DIAGS / "q4_i2c_pullups.png")

    q5 = '''<svg xmlns="http://www.w3.org/2000/svg" width="760" height="230" viewBox="0 0 760 230">
  <rect width="760" height="230" fill="#f8fafc" rx="8" stroke="#cbd5e1"/>
  <text x="24" y="30" font-family="DejaVu Sans, Arial, sans-serif" font-size="14" font-weight="bold" fill="#0f172a">Q5: 8-Byte Packet Time at 9600 Baud 8N1 (Wait for TXC0 Before Sleep)</text>
  <rect x="40" y="55" width="540" height="44" rx="5" fill="#dbeafe" stroke="#2563eb" stroke-width="1.8"/>
  <text x="310" y="82" font-family="DejaVu Sans Mono, monospace" font-size="12" font-weight="bold" fill="#1e40af" text-anchor="middle">Bytes 0..6 (70 bits = 7.29 ms)</text>
  <rect x="582" y="55" width="130" height="44" rx="5" fill="#ede9fe" stroke="#7c3aed" stroke-width="1.8"/>
  <text x="647" y="82" font-family="DejaVu Sans Mono, monospace" font-size="11.5" font-weight="bold" fill="#5b21b6" text-anchor="middle">Byte 7 (1.04 ms)</text>

  <line x1="582" y1="99" x2="582" y2="146" stroke="#dc2626" stroke-width="2" stroke-dasharray="4,3"/>
  <text x="574" y="142" font-family="DejaVu Sans Mono, monospace" font-size="11" font-weight="bold" fill="#dc2626" text-anchor="end">UDRE0 = 1 (Still shifting Byte 7! Do NOT sleep)</text>
  <line x1="712" y1="99" x2="712" y2="172" stroke="#16a34a" stroke-width="2.5"/>
  <text x="704" y="168" font-family="DejaVu Sans Mono, monospace" font-size="11" font-weight="bold" fill="#15803d" text-anchor="end">TXC0 = 1 (Stop bit finished @ 8.33 ms -&gt; Safe to sleep)</text>

  <text x="380" y="205" font-family="DejaVu Sans, Arial, sans-serif" font-size="11.5" fill="#0f172a" text-anchor="middle">8 bytes × 10 bits/byte (1 start + 8 data + 1 stop) = 80 bits / 9600 bps = 8.33 ms</text>
</svg>'''
    render_svg(q5, DIAGS / "q5_uart_sleep_timing.png")


if __name__ == "__main__":
    make_zoom_crops()
    make_question_diagrams()
    print("Generated zoom crops and Q1-Q5 diagrams!")
