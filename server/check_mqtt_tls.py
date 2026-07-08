#!/usr/bin/env python3
"""
Check MQTT over TLS connectivity without client certificate authentication.
"""

import argparse
import ssl
import sys
import socket
from typing import Optional
from urllib.parse import urlparse


DEFAULT_URL = "mqtts://lurj7988.cn"


def parse_mqtt_url(url: str) -> tuple[str, int, bool]:
    parsed = urlparse(url)
    if parsed.scheme not in ("mqtt", "mqtts"):
        raise ValueError("URL scheme must be mqtt:// or mqtts://")

    host = parsed.hostname
    if not host:
        raise ValueError("MQTT URL must include a host")

    port = parsed.port or (8883 if parsed.scheme == "mqtts" else 1883)
    return host, port, parsed.scheme == "mqtts"


def encode_remaining_length(value: int) -> bytes:
    encoded = bytearray()
    while True:
        digit = value % 128
        value //= 128
        if value > 0:
            digit |= 0x80
        encoded.append(digit)
        if value == 0:
            return bytes(encoded)


def encode_utf8(value: str) -> bytes:
    data = value.encode("utf-8")
    return len(data).to_bytes(2, "big") + data


def build_connect_packet(client_id: str) -> bytes:
    variable_header = (
        encode_utf8("MQTT")
        + bytes([4])  # MQTT 3.1.1
        + bytes([0x02])  # clean session
        + (30).to_bytes(2, "big")  # keepalive seconds
    )
    payload = encode_utf8(client_id)
    remaining_length = encode_remaining_length(len(variable_header) + len(payload))
    return bytes([0x10]) + remaining_length + variable_header + payload


def read_connack(sock: socket.socket) -> tuple[int, int]:
    header = sock.recv(4)
    if len(header) < 4:
        raise ConnectionError(f"Short CONNACK response: {header!r}")
    packet_type = header[0] >> 4
    if packet_type != 2:
        raise ConnectionError(f"Expected CONNACK, got packet type {packet_type}")
    return header[2], header[3]


def check_connection(url: str, timeout: float, insecure: bool, cafile: Optional[str]) -> int:
    host, port, use_tls = parse_mqtt_url(url)
    print(f"Connecting to {host}:{port} ({'TLS' if use_tls else 'plain MQTT'})...")

    try:
        raw_sock = socket.create_connection((host, port), timeout=timeout)
        raw_sock.settimeout(timeout)
        if use_tls:
            if insecure:
                print("TLS certificate verification is disabled for connectivity debugging.")
                context = ssl._create_unverified_context()
            else:
                context = ssl.create_default_context()
                if cafile:
                    context.load_verify_locations(cafile=cafile)
            sock = context.wrap_socket(raw_sock, server_hostname=host)
        else:
            sock = raw_sock
    except Exception as exc:
        print(f"TCP/TLS connection failed: {exc}", file=sys.stderr)
        return 1

    with sock:
        try:
            sock.sendall(build_connect_packet("signal-vault-check"))
            session_present, return_code = read_connack(sock)
        except Exception as exc:
            print(f"MQTT handshake failed: {exc}", file=sys.stderr)
            return 1

        if return_code == 0:
            print(f"MQTT connection OK (session_present={session_present})")
            return 0

        print(f"MQTT connection rejected with CONNACK code {return_code}", file=sys.stderr)
        return 1


def main() -> int:
    parser = argparse.ArgumentParser(description="Check MQTT/MQTTS connectivity.")
    parser.add_argument("--url", default=DEFAULT_URL, help=f"MQTT URL, default: {DEFAULT_URL}")
    parser.add_argument("--timeout", type=float, default=10, help="Connection timeout in seconds")
    parser.add_argument(
        "--cafile",
        default=None,
        help="Extra CA certificate bundle used to verify the broker",
    )
    parser.add_argument(
        "--insecure",
        action="store_true",
        help="Disable TLS certificate verification for connectivity debugging",
    )
    args = parser.parse_args()

    try:
        return check_connection(args.url, args.timeout, args.insecure, args.cafile)
    except Exception as exc:
        print(f"Invalid configuration: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
