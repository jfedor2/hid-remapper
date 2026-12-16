#!/usr/bin/env python3

# Config tool for firmware with the protobuf config.
#
#   pb_config.py info                 print DeviceInfo
#   pb_config.py get                  print the config as JSON
#   pb_config.py set [--no-persist]   write the config from JSON on stdin
#   pb_config.py persist              persist the running config
#   pb_config.py hw-get               print the stored hardware config (pin overrides)
#   pb_config.py hw-set               write the hardware config from JSON on stdin
#   pb_config.py reboot               reboot the device
#   pb_config.py set-registers N=V..  set registers (numbered from 1) to values (1.5, -2, ...)
#
# Needs protoc and the Python protobuf module: config_pb2 is generated from
# proto/config.proto on the fly.

import argparse
import binascii
import importlib
import os
import struct
import subprocess
import sys
import tempfile
import time

import hid

CONFIG_USAGE_PAGE = 0xFF00
CONFIG_USAGE = 0x0020
REPORT_ID_CONFIG = 100

FRAMING_VERSION = 19
REPORT_SIZE = 63
DATA_SIZE = REPORT_SIZE - 6  # version, command, data, crc32
RESPONSE_DATA_SIZE = REPORT_SIZE - 4
WRITE_CHUNK_MAX = 52

READ_BEGIN = 30
READ_CHUNK = 31
WRITE_BEGIN = 32
WRITE_CHUNK = 33
WRITE_COMMIT = 34
PERSIST = 35
REBOOT = 36
SET_REGISTERS = 37
SET_REGISTERS_MAX = 9

BLOB_CONFIG = 0
BLOB_DEVICE_INFO = 1
BLOB_HARDWARE_CONFIG = 2

STATUS = {
    0: "UNKNOWN",
    1: "OK",
    2: "BAD_BLOB_ID",
    3: "TOO_BIG",
    4: "BAD_OFFSET",
    5: "CRC_MISMATCH",
    6: "DECODE_ERROR",
    7: "INVALID",
    8: "READ_ONLY",
    9: "NOTHING_TO_PERSIST",
    10: "NOT_WRITABLE",
    11: "BAD_COMMAND",
    12: "NEWER_VERSION",
    13: "CONFIG_TOO_BIG",
}
STATUS_OK = 1


def load_config_pb2():
    proto_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "proto")
    with tempfile.TemporaryDirectory(prefix="hid_remapper_pb_") as out_dir:
        subprocess.run(
            ["protoc", "-I" + proto_dir, "--python_out=" + out_dir, os.path.join(proto_dir, "config.proto")],
            check=True,
        )
        sys.path.insert(0, out_dir)
        module = importlib.import_module("config_pb2")
        sys.path.remove(out_dir)
    return module


class Device:
    def __init__(self, name=None):
        devices = [
            d
            # any VID:PID: the emulated device type can change it
            for d in hid.enumerate()
            if d["usage_page"] == CONFIG_USAGE_PAGE
            and d["usage"] == CONFIG_USAGE
            and (name is None or name in (d["product_string"] or "") or name == d["serial_number"])
        ]
        if len(devices) == 0:
            raise Exception("No HID Remapper devices found.")
        if len(devices) > 1:
            raise Exception(
                "More than one HID Remapper device found, pick one with --device (name or serial number): "
                + ", ".join("%r (%s)" % (d["product_string"], d["serial_number"]) for d in devices)
            )
        self.dev = hid.Device(path=devices[0]["path"])

    def command(self, command, data=b"", response=True):
        payload = struct.pack("<BB", FRAMING_VERSION, command) + data
        payload += b"\x00" * (REPORT_SIZE - 4 - len(payload))
        payload += struct.pack("<L", binascii.crc32(payload))
        self.dev.send_feature_report(bytes([REPORT_ID_CONFIG]) + payload)
        if not response:
            return None
        delay = 0.002
        for _ in range(10):
            r = self.dev.get_feature_report(REPORT_ID_CONFIG, REPORT_SIZE + 1)
            if len(r) >= REPORT_SIZE + 1:
                r = r[1 : REPORT_SIZE + 1]
                if struct.unpack("<L", r[RESPONSE_DATA_SIZE:])[0] != binascii.crc32(r[:RESPONSE_DATA_SIZE]):
                    raise Exception("CRC mismatch in response")
                return r[:RESPONSE_DATA_SIZE]
            time.sleep(delay)
            delay *= 2
        raise Exception("No response to command {}".format(command))

    def check_status(self, r, what):
        if r[0] != STATUS_OK:
            raise Exception("{} failed: {}".format(what, STATUS.get(r[0], r[0])))

    def read_blob(self, blob):
        r = self.command(READ_BEGIN, struct.pack("<B", blob))
        self.check_status(r, "READ_BEGIN")
        length, crc = struct.unpack_from("<LL", r, 1)
        data = b""
        while len(data) < length:
            r = self.command(READ_CHUNK, struct.pack("<L", len(data)))
            data += r[: min(RESPONSE_DATA_SIZE, length - len(data))]
        if binascii.crc32(data) != crc:
            raise Exception("CRC mismatch in blob")
        return data

    def write_blob(self, blob, data, persist):
        self.check_status(self.command(WRITE_BEGIN, struct.pack("<BL", blob, len(data))), "WRITE_BEGIN")
        for offset in range(0, len(data), WRITE_CHUNK_MAX):
            chunk = data[offset : offset + WRITE_CHUNK_MAX]
            self.check_status(
                self.command(WRITE_CHUNK, struct.pack("<LB", offset, len(chunk)) + chunk), "WRITE_CHUNK"
            )
        self.check_status(
            self.command(WRITE_COMMIT, struct.pack("<LB", binascii.crc32(data), 1 if persist else 0)),
            "WRITE_COMMIT",
        )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--device", help="pick the device whose product name contains this, or with this serial number")
    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("info")
    sub.add_parser("get")
    s = sub.add_parser("set")
    s.add_argument("--no-persist", action="store_true")
    sub.add_parser("persist")
    sub.add_parser("hw-get")
    sub.add_parser("hw-set")
    sub.add_parser("reboot")
    s = sub.add_parser("set-registers")
    s.add_argument("assignments", nargs="+", metavar="N=V", help="register number (from 1) and value")
    args = parser.parse_args()

    pb = load_config_pb2()
    from google.protobuf import json_format

    device = Device(args.device)

    if args.cmd == "info":
        info = pb.DeviceInfo()
        info.ParseFromString(device.read_blob(BLOB_DEVICE_INFO))
        print(json_format.MessageToJson(info, preserving_proto_field_name=True))
    elif args.cmd == "get":
        config = pb.Config()
        config.ParseFromString(device.read_blob(BLOB_CONFIG))
        print(json_format.MessageToJson(config, preserving_proto_field_name=True))
    elif args.cmd == "set":
        config = json_format.Parse(sys.stdin.read(), pb.Config())
        device.write_blob(BLOB_CONFIG, config.SerializeToString(), not args.no_persist)
    elif args.cmd == "persist":
        r = device.command(PERSIST)
        device.check_status(r, "PERSIST")
    elif args.cmd == "hw-get":
        hw = pb.HardwareConfig()
        hw.ParseFromString(device.read_blob(BLOB_HARDWARE_CONFIG))
        print(json_format.MessageToJson(hw, preserving_proto_field_name=True))
    elif args.cmd == "hw-set":
        hw = json_format.Parse(sys.stdin.read(), pb.HardwareConfig())
        device.write_blob(BLOB_HARDWARE_CONFIG, hw.SerializeToString(), True)
    elif args.cmd == "reboot":
        device.command(REBOOT, response=False)
    elif args.cmd == "set-registers":
        entries = []
        for a in args.assignments:
            n, v = a.split("=")
            entries.append(struct.pack("<Hl", int(n), round(float(v) * 1000)))
        for i in range(0, len(entries), SET_REGISTERS_MAX):
            device.command(SET_REGISTERS, b"".join(entries[i : i + SET_REGISTERS_MAX]), response=False)


if __name__ == "__main__":
    main()
