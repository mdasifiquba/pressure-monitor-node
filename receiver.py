#!/usr/bin/env python3
"""
Pressure Monitor Node - UART Packet Receiver & Decoder
Decodes 8-byte binary frames (9600 baud, 8N1), validates CRC-8/SMBus,
and tracks missed packets using the 16-bit sequence counter.

Usage:
  python3 receiver.py --demo          # Verify against captured Wokwi packets
  python3 receiver.py --port /dev/ttyUSB0 --baud 9600
"""

import argparse
import sys

PACKET_LEN = 8
START_BYTE = 0xAA


def crc8_smbus(data: bytes) -> int:
    crc = 0x00
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x80:
                crc = ((crc << 1) ^ 0x07) & 0xFF
            else:
                crc = (crc << 1) & 0xFF
    return crc


class PacketDecoder:
    def __init__(self) -> None:
        self.buf = bytearray()
        self.last_seq: int | None = None
        self.valid_count = 0
        self.bad_crc_count = 0
        self.missed_count = 0

    def feed(self, chunk: bytes) -> list[dict]:
        self.buf.extend(chunk)
        decoded = []

        while len(self.buf) >= PACKET_LEN:
            if self.buf[0] != START_BYTE:
                self.buf.pop(0)
                continue

            frame = bytes(self.buf[:PACKET_LEN])
            expected_crc = crc8_smbus(frame[:7])
            actual_crc = frame[7]

            if expected_crc != actual_crc:
                self.bad_crc_count += 1
                print(
                    f"[BAD CRC] frame={frame.hex(' ').upper()} "
                    f"expected=0x{expected_crc:02X} got=0x{actual_crc:02X}"
                )
                self.buf.pop(0)
                continue

            del self.buf[:PACKET_LEN]
            dev_id = frame[1]
            pressure_kpa = (frame[2] << 8) | frame[3]
            flags = frame[4]
            seq = (frame[5] << 8) | frame[6]

            missed_now = 0
            if self.last_seq is not None:
                expected_seq = (self.last_seq + 1) & 0xFFFF
                if seq != expected_seq:
                    missed_now = (seq - expected_seq) & 0xFFFF
                    self.missed_count += missed_now
            self.last_seq = seq
            self.valid_count += 1

            flag_names = []
            if flags & 0x01:
                flag_names.append("LOW_PRESSURE")
            if flags & 0x02:
                flag_names.append("RAPID_DROP")
            if flags & 0x04:
                flag_names.append("ALARM_PACKET")
            if not flag_names:
                flag_names.append("NORMAL_PERIODIC")

            decoded.append(
                {
                    "dev_id": dev_id,
                    "pressure_kpa": pressure_kpa,
                    "flags": flags,
                    "flag_names": flag_names,
                    "seq": seq,
                    "crc": actual_crc,
                    "missed_now": missed_now,
                }
            )
            print(
                f"[OK] dev=0x{dev_id:02X} seq={seq:04d} "
                f"pressure={pressure_kpa:3d} kPa flags=0x{flags:02X} "
                f"({' | '.join(flag_names)}) crc=0x{actual_crc:02X}"
                + (f" [MISSED={missed_now}]" if missed_now else "")
            )

        return decoded


def run_demo() -> int:
    # Live packets captured from Wokwi simulation + 1 injected bad CRC + 1 skipped seq test
    samples = [
        bytes.fromhex("AA 01 00 9E 07 00 00 D5"),  # 158 kPa LOW_PRESSURE | RAPID_DROP | ALARM
        bytes.fromhex("AA 01 00 9E 01 00 01 AF"),  # 158 kPa LOW_PRESSURE (30s periodic)
        bytes.fromhex("AA 01 00 B9 01 00 02 0A"),  # 185 kPa LOW_PRESSURE (hysteresis hold)
        bytes.fromhex("AA 01 00 E5 06 00 03 0F"),  # 229 kPa RAPID_DROP | ALARM
        bytes.fromhex("AA 01 00 E5 00 00 04 67"),  # 229 kPa NORMAL (30s periodic)
        bytes.fromhex("AA 01 00 E5 00 00 04 FF"),  # Corrupted CRC test
        bytes.fromhex("AA 01 00 9E 07 00 06 C7"),  # Seq 5 skipped -> missed=1 detected!
        bytes.fromhex("AA 01 00 9E 01 00 07 BD"),  # Seq 7 normal follow-up
    ]
    dec = PacketDecoder()
    for pkt in samples:
        dec.feed(pkt)
    print(
        f"\nSummary: valid={dec.valid_count}, "
        f"bad_crc={dec.bad_crc_count}, missed={dec.missed_count}"
    )
    return 0


def run_serial(port: str, baud: int) -> int:
    try:
        import serial  # type: ignore
    except ImportError:
        print("Error: pyserial is required for --port mode (pip install pyserial).", file=sys.stderr)
        return 1

    dec = PacketDecoder()
    print(f"Listening on {port} @ {baud} 8N1...")
    with serial.Serial(port, baudrate=baud, timeout=0.2) as ser:
        while True:
            data = ser.read(64)
            if data:
                dec.feed(data)


def main() -> int:
    parser = argparse.ArgumentParser(description="ABCRL Pressure Monitor UART Decoder")
    parser.add_argument("--port", help="Serial port path (e.g. /dev/ttyUSB0 or COM3)")
    parser.add_argument("--baud", type=int, default=9600, help="Baud rate (default: 9600)")
    parser.add_argument("--demo", action="store_true", help="Run self-test on captured Wokwi packets")
    args = parser.parse_args()

    if args.port:
        return run_serial(args.port, args.baud)
    return run_demo()


if __name__ == "__main__":
    raise SystemExit(main())
