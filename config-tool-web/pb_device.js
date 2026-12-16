// Protobuf config protocol, shared by the config tool pages. Needs protobufjs
// loaded as a global (protobuf) and config.proto next to the page (proto/config.proto,
// not in this directory: a symbolic link for development, a copy where it's published).

import crc32 from './crc.js';

const REPORT_ID_CONFIG = 100;

export const PB_FRAMING_VERSION = 19;
export const PB_REPORT_SIZE = 63;
export const PB_RESPONSE_DATA_SIZE = PB_REPORT_SIZE - 4;
export const PB_WRITE_CHUNK_MAX = 52;

export const READ_BEGIN = 30;
export const READ_CHUNK = 31;
export const WRITE_BEGIN = 32;
export const WRITE_CHUNK = 33;
export const WRITE_COMMIT = 34;
export const PERSIST = 35;
export const REBOOT = 36;

export const BLOB_CONFIG = 0;
export const BLOB_DEVICE_INFO = 1;
export const BLOB_HARDWARE_CONFIG = 2;

export const STATUS_OK = 1;
export const STATUS_INVALID = 7;
const STATUS_MESSAGES = {
    0: 'no status',
    2: 'bad blob id',
    3: 'configuration too big',
    4: 'bad offset',
    5: 'CRC mismatch',
    6: 'the device rejected the configuration',
    7: 'invalid request',
    8: 'read-only',
    9: 'nothing to persist',
    10: 'flash not writable',
    11: 'bad command',
    12: 'the configuration is from a newer version of HID Remapper than the firmware on the device, update the firmware',
    13: 'the configuration has more mappings, macros, expressions or quirks than the device has room for',
};

// DeviceInfo.compat_version values these pages work with.
export const SUPPORTED_COMPAT_VERSION = 1;

async function load_pb_types() {
    let root;
    try {
        // keepCase: use the field names from the .proto, not camelCase versions
        root = await new protobuf.Root().load('config.proto', { keepCase: true });
    } catch (e) {
        throw new Error('Missing config.proto.');
    }
    return {
        'Config': root.lookupType('hid_remapper.Config'),
        'DeviceInfo': root.lookupType('hid_remapper.DeviceInfo'),
        'HardwareConfig': root.lookupType('hid_remapper.HardwareConfig'),
        'ExprOp': root.lookupEnum('hid_remapper.ExprOp'),
        'Feature': root.lookupEnum('hid_remapper.Feature'),
        'Variant': root.lookupEnum('hid_remapper.Variant'),
    };
}

export const pb_types = load_pb_types();

export function sleep(ms) {
    return new Promise(resolve => setTimeout(resolve, ms));
}

function u32le(value) {
    let bytes = new Uint8Array(4);
    new DataView(bytes.buffer).setUint32(0, value, true);
    return bytes;
}

function concat_bytes(...parts) {
    const result = new Uint8Array(parts.reduce((n, part) => n + part.length, 0));
    let pos = 0;
    for (const part of parts) {
        result.set(part, pos);
        pos += part.length;
    }
    return result;
}

export async function pb_command(device, command, payload = new Uint8Array(0)) {
    let buffer = new ArrayBuffer(PB_REPORT_SIZE);
    let bytes = new Uint8Array(buffer);
    bytes[0] = PB_FRAMING_VERSION;
    bytes[1] = command;
    bytes.set(payload, 2);
    let dataview = new DataView(buffer);
    dataview.setUint32(PB_RESPONSE_DATA_SIZE, crc32(dataview, PB_RESPONSE_DATA_SIZE), true);

    await device.sendFeatureReport(REPORT_ID_CONFIG, buffer);
}

// Response to the last command: PB_RESPONSE_DATA_SIZE bytes.
export async function pb_response(device, attempts = 10) {
    let delay = 2;
    while (true) {
        const data_with_report_id = await device.receiveFeatureReport(REPORT_ID_CONFIG);
        const data = new DataView(data_with_report_id.buffer, data_with_report_id.byteOffset + 1);
        if (data.byteLength >= PB_REPORT_SIZE) {
            if (data.getUint32(PB_RESPONSE_DATA_SIZE, true) != crc32(data, PB_RESPONSE_DATA_SIZE)) {
                throw new Error('CRC error.');
            }
            return new Uint8Array(data.buffer, data.byteOffset, PB_RESPONSE_DATA_SIZE);
        }
        if ((--attempts) <= 0) {
            throw new Error('No response from the device.');
        }
        await sleep(delay);
        delay *= 2;
    }
}

async function pb_request(device, command, payload) {
    await pb_command(device, command, payload);
    return await pb_response(device);
}

export class StatusError extends Error {
    constructor(what, status) {
        super(what + ' failed: ' + (STATUS_MESSAGES[status] ?? ('status ' + status)) + '.');
        this.status = status;
    }
}

function check_status(response, what) {
    if (response[0] != STATUS_OK) {
        throw new StatusError(what, response[0]);
    }
}

export async function read_blob(device, blob) {
    const r = await pb_request(device, READ_BEGIN, Uint8Array.of(blob));
    check_status(r, 'Reading from the device');
    const view = new DataView(r.buffer, r.byteOffset, r.byteLength);
    const length = view.getUint32(1, true);
    const crc = view.getUint32(5, true);

    let data = new Uint8Array(length);
    for (let offset = 0; offset < length; offset += PB_RESPONSE_DATA_SIZE) {
        const chunk = await pb_request(device, READ_CHUNK, u32le(offset));
        data.set(chunk.subarray(0, Math.min(PB_RESPONSE_DATA_SIZE, length - offset)), offset);
    }

    if (crc32(new DataView(data.buffer), length) != crc) {
        throw new Error('CRC error.');
    }
    return data;
}

export async function write_blob(device, blob, data, persist) {
    check_status(
        await pb_request(device, WRITE_BEGIN, concat_bytes(Uint8Array.of(blob), u32le(data.length))),
        'Saving to the device');
    for (let offset = 0; offset < data.length; offset += PB_WRITE_CHUNK_MAX) {
        const chunk = data.subarray(offset, offset + PB_WRITE_CHUNK_MAX);
        check_status(
            await pb_request(device, WRITE_CHUNK, concat_bytes(u32le(offset), Uint8Array.of(chunk.length), chunk)),
            'Saving to the device');
    }
    const crc = crc32(new DataView(data.buffer, data.byteOffset, data.length), data.length);
    check_status(
        await pb_request(device, WRITE_COMMIT, concat_bytes(u32le(crc), Uint8Array.of(persist ? 1 : 0))),
        'Saving to the device');
}

// Returns null if the device doesn't speak this protocol (older firmware).
export async function probe(device) {
    try {
        await pb_command(device, READ_BEGIN, Uint8Array.of(BLOB_DEVICE_INFO));
        return await pb_response(device, 6);
    } catch (e) {
        return null;
    }
}

export async function read_device_info(device) {
    const pb = await pb_types;
    return pb.DeviceInfo.decode(await read_blob(device, BLOB_DEVICE_INFO));
}
