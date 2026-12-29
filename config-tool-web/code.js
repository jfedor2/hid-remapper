import crc32 from './crc.js';
import usages, { target_tlc } from './usages.js';
import examples from './examples.js';
import * as pbdev from './pb_device.js';
import { setup_hardware, clear_hardware, read_hardware, show_hardware, changed_hardware, write_hardware } from './hardware.js';
import { BLOB_CONFIG, BLOB_DEVICE_INFO, READ_BEGIN, SUPPORTED_COMPAT_VERSION, sleep } from './pb_device.js';

const REPORT_ID_CONFIG = 100;
const REPORT_ID_MONITOR = 101;
const REPORT_ID_LOG = 102;
const MAX_LOG_LINES = 1000;
const MONITOR_VALUE_MASK = 0x03;
const MONITOR_END = 0;
const MONITOR_VALUE_1 = 2;
const MONITOR_VALUE_FOLLOWS = 3;
const MONITOR_HAS_PORT = 1 << 2;
const MONITOR_HAS_PAGE = 1 << 3;
const MONITOR_HAS_TLC = 1 << 4;
const CONFIG_SIZE = 32;
// Version of the JSON config file format, of the legacy config protocol and the
// Config message's config_version.
const CONFIG_VERSION = 19;
const ANY_PORT = '0.0.0.0';
const VENDOR_ID = 0xCAFE;
const PRODUCT_ID = 0xBAF2;
const DEFAULT_UNMAPPED_PASSTHROUGH_LAYER_MASK = 0xFF;
const DEFAULT_PARTIAL_SCROLL_TIMEOUT = 1000000;
const DEFAULT_TAP_HOLD_THRESHOLD = 200000;
const DEFAULT_GPIO_DEBOUNCE_TIME = 5;
const DEFAULT_SCALING = 1000;
const DEFAULT_MACRO_ENTRY_DURATION = 1;
const MAX_MACRO_ENTRY_DURATION = 65535;
const DEFAULT_MACRO_VALUE = 1;
const MAX_MACRO_VALUE = 0x7FFFFF;
const CUSTOM_DESCRIPTOR_NUMBER = 6;
const BOOT_PROTOCOL_KEYBOARD = 1;  // Config.boot_protocol
const BOOT_PROTOCOL_NONE = 0;
const CUSTOM_DESCRIPTOR_MAX_SIZE = 1024;
const STATUS_DECODE_ERROR = 6;

const NLAYERS = 8;
// How many we show at least. There can be more.
const MIN_MACROS = 32;
const MIN_EXPRESSIONS = 8;
const MIN_REGISTERS = 32;
// The device tells us its limits (custom builds can have higher ones), these are
// for when there's no device, and the highest there's room for in usages.
const DEFAULT_MAX_MACROS = 128;
const DEFAULT_MAX_EXPRESSIONS = 128;
const DEFAULT_MAX_REGISTERS = 256;
const MAX_NUMBERED = 0xFFFF;
const MACRO_USAGE_PAGE = 0xFFF20000;

const LAYERS_USAGE_PAGE = 0xFFF10000;
const EXPR_USAGE_PAGE = 0xFFF30000;
const REGISTER_USAGE_PAGE = 0xFFF50000;
const UNLOCK_CONFIG_USAGE = 0xFFFA0001;
const MIDI_USAGE_PAGE = 0xFFF70000;
const BUTTON_USAGE_PAGE = 0x00090000;

// Commands that are the same in the legacy and the protobuf config protocol.
const RESET_INTO_BOOTSEL = 1;
const GET_CONFIG = 3;  // legacy, only used to detect older firmware
const PAIR_NEW_DEVICE = 12;
const CLEAR_BONDS = 13;
const SET_MONITOR_ENABLED = 22;


const ops = {
    "PUSH": 0,
    "PUSH_HEX": 1,
    "INPUT_STATE_RAW": 2,
    "ADD": 3,
    "MUL": 4,
    "EQ": 5,
    "TIME": 6,
    "MOD": 7,
    "GT": 8,
    "NOT": 9,
    "INPUT_STATE_BINARY": 10,
    "ABS": 11,
    "DUP": 12,
    "SIN": 13,
    "COS": 14,
    "DEBUG": 15,
    "AUTO_REPEAT": 16,
    "RELU": 17,
    "CLAMP": 18,
    "SCALING": 19,
    "LAYER_STATE": 20,
    "STICKY_STATE": 21,
    "TAP_STATE": 22,
    "HOLD_STATE": 23,
    "BITWISE_OR": 24,
    "BITWISE_AND": 25,
    "BITWISE_NOT": 26,
    "PREV_INPUT_STATE_RAW": 27,
    "PREV_INPUT_STATE_BINARY": 28,
    "STORE": 29,
    "RECALL": 30,
    "SQRT": 31,
    "ATAN2": 32,
    "ROUND": 33,
    "PORT": 34,
    "DPAD": 35,
    "EOL": 36,
    "INPUT_STATE_FP32": 37,
    "PREV_INPUT_STATE_FP32": 38,
    "MIN": 39,
    "MAX": 40,
    "IFTE": 41,
    "DIV": 42,
    "SWAP": 43,
    "MONITOR": 44,
    "SIGN": 45,
    "SUB": 46,
    "PRINT_IF": 47,
    "TIME_SEC": 48,
    "LT": 49,
    "PLUGGED_IN": 50,
    "INPUT_STATE": 51,
    "PREV_INPUT_STATE": 52,
    "DEADZONE": 53,
    "DEADZONE2": 54,
    "PUSH_USAGE": 55,
    "COMMENT": 56,
    "AND": 57,
    "OR": 58,
    "MACROQ": 59,
};

const opcodes = Object.fromEntries(Object.entries(ops).map(([key, value]) => [value, key]));

const expr_re = /((?:\/\*.*?\*\/)?)((?:(?!\/\*).)*)/gs;

let device = null;
// A device with older firmware that we can only send to the bootloader. The rest of
// the UI behaves as if nothing was connected.
let outdated_device = null;
let outdated_device_version = null;
let device_info = null;
const pb_types_promise = pbdev.pb_types;
let source_modal = null;
let target_modal = null;
let extra_usages = { 'source': [], 'target': [] };
let config = {
    'version': CONFIG_VERSION,
    'unmapped_passthrough_layers': [0, 1, 2, 3, 4, 5, 6, 7],
    'partial_scroll_timeout': DEFAULT_PARTIAL_SCROLL_TIMEOUT,
    'tap_hold_threshold': DEFAULT_TAP_HOLD_THRESHOLD,
    'gpio_debounce_time_ms': DEFAULT_GPIO_DEBOUNCE_TIME,
    'interval_override': 0,
    'our_descriptor_number': 0,
    'boot_protocol': BOOT_PROTOCOL_KEYBOARD,
    'ignore_auth_dev_inputs': false,
    'gpio_output_mode': 0,
    'input_labels': 0,
    'normalize_gamepad_inputs': true,
    'force_high_resolution_scroll': false,
    'lock_configuration': false,
    'custom_descriptor': '',
    'custom_vendor_id': '0x0000',
    'custom_product_id': '0x0000',
    mappings: [{
        'source_usage': '0x00000000',
        'target_usage': '0x00000000',
        'layers': [0],
        'sticky': false,
        'tap': false,
        'hold': false,
        'scaling': DEFAULT_SCALING,
        'source_port': ANY_PORT,
        'target_port': ANY_PORT,
    }],
    macros: [],
    expressions: [
        '', '', '', '', '', '', '', ''
    ],
    quirks: [],
};
let monitor_enabled = false;
let connected_devices_timer = null;
let monitor_min_val = {};
let monitor_max_val = {};
let unique_id_counter = 0;
let save_to_device_checkmark_timeout_id = null;
let busy = false;
const ignored_usages = new Set([
]);
let modal_return_mapping = null;
let modal_return_element = null;

document.addEventListener("DOMContentLoaded", function () {
    pb_types_promise.catch((e) => display_error(e.message));
    document.getElementById("open_device").addEventListener("click", open_device);
    document.getElementById("load_from_device").addEventListener("click", load_from_device);
    document.getElementById("save_to_device").addEventListener("click", save_to_device);
    document.getElementById("add_mapping").addEventListener("click", add_mapping_onclick);
    document.getElementById("add_macro").addEventListener("click", add_macro_onclick);
    document.getElementById("add_expression").addEventListener("click", add_expression_onclick);
    document.getElementById("download_json").addEventListener("click", download_json);
    document.getElementById("upload_json").addEventListener("click", upload_json);
    document.getElementById("flash_firmware").addEventListener("click", flash_firmware);
    document.getElementById("restart_device").addEventListener("click", restart_device);
    document.getElementById("pair_new_device").addEventListener("click", pair_new_device);
    document.getElementById("clear_bonds").addEventListener("click", clear_bonds);
    document.getElementById("monitor_clear").addEventListener("click", monitor_clear);
    document.getElementById("file_input").addEventListener("change", file_uploaded);
    document.getElementById("add_quirk").addEventListener("click", add_empty_quirk);

    device_buttons_set_disabled_state(true);

    document.getElementById("partial_scroll_timeout_input").addEventListener("change", partial_scroll_timeout_onchange);
    document.getElementById("tap_hold_threshold_input").addEventListener("change", tap_hold_threshold_onchange);
    document.getElementById("gpio_debounce_time_input").addEventListener("change", gpio_debounce_time_onchange);
    for (let i = 0; i < NLAYERS; i++) {
        document.getElementById("unmapped_passthrough_checkbox" + i).addEventListener("change", unmapped_passthrough_onchange);
    }
    document.getElementById("interval_override_dropdown").addEventListener("change", interval_override_onchange);
    document.getElementById("our_descriptor_number_dropdown").addEventListener("change", our_descriptor_number_onchange);
    document.getElementById("boot_protocol_dropdown").addEventListener("change", boot_protocol_onchange);
    document.getElementById("custom_descriptor_input").addEventListener("input", custom_descriptor_oninput);
    document.getElementById("custom_vendor_id_input").addEventListener("change", custom_id_onchange('custom_vendor_id'));
    document.getElementById("custom_product_id_input").addEventListener("change", custom_id_onchange('custom_product_id'));
    document.getElementById("gpio_output_mode_dropdown").addEventListener("change", gpio_output_mode_onchange);
    document.getElementById("input_labels_dropdown").addEventListener("change", input_labels_onchange("input_labels_dropdown"));
    document.getElementById("ignore_auth_dev_inputs_checkbox").addEventListener("change", ignore_auth_dev_inputs_onchange);
    document.getElementById("normalize_gamepad_inputs_checkbox").addEventListener("change", normalize_gamepad_inputs_onchange);
    document.getElementById("force_high_resolution_scroll_checkbox").addEventListener("change", force_high_resolution_scroll_onchange);
    document.getElementById("lock_configuration_checkbox").addEventListener("change", lock_configuration_onchange);

    document.getElementById("nav-log-tab").addEventListener("shown.bs.tab", scroll_log_to_bottom);
    document.getElementById("nav-monitor-tab").addEventListener("shown.bs.tab", monitor_tab_shown);
    document.getElementById("nav-monitor-tab").addEventListener("hide.bs.tab", monitor_tab_hide);

    document.getElementById("input-column-header").addEventListener("click", sort_by(['source_port', 'source_usage', 'target_usage', 'layers']));
    document.getElementById("output-column-header").addEventListener("click", sort_by(['target_usage', 'source_port', 'source_usage', 'layers']));
    document.getElementById("layer-column-header").addEventListener("click", sort_by(['layers', 'source_port', 'source_usage', 'target_usage']));

    if ("hid" in navigator) {
        navigator.hid.addEventListener('disconnect', hid_on_disconnect);
    } else {
        display_error("Your browser doesn't support WebHID. Try Chrome (desktop version) or a Chrome-based browser.");
    }

    setup_examples();
    setup_hardware();
    clear_hardware();
    source_modal = new bootstrap.Modal(document.getElementById('source_usage_modal'), {});
    target_modal = new bootstrap.Modal(document.getElementById('target_usage_modal'), {});
    set_ui_state();
});

async function open_device() {
    if (busy) {
        return;
    }
    busy = true;

    clear_error();
    clear_hardware();
    outdated_device = null;
    let success = false;

    try {
        const devices = await navigator.hid.requestDevice({
            filters: [{ usagePage: 0xFF00, usage: 0x0020 }]
        });
        const config_interface = devices?.find(d => d.collections.some(c => c.usagePage == 0xff00));
        if (config_interface !== undefined) {
            device = config_interface;
            if (!device.opened) {
                await device.open().catch((err) => { display_error(err + "\nIf you're on Linux, you might need to give yourself permissions to the appropriate /dev/hidraw* device."); });
            }
            success = device.opened;
            success &&= await check_device_version();
            if (outdated_device_version !== null) {
                outdated_device = device;
                show_outdated_device_error();
            }
            if (success) {
                device.addEventListener('inputreport', input_report_received);
                await set_monitor_enabled(monitor_enabled);
                await get_usages_from_device();
                setup_usages_modals();
                await device_feature_buttons_set_visibility();
            }
        }
    } catch (e) {
        display_error(e);
    }

    device_buttons_set_disabled_state(!success);

    if (!success) {
        device = null;
    }

    busy = false;
}

async function load_from_device() {
    if (device == null) {
        return;
    }

    if (busy) {
        return;
    }
    busy = true;

    clear_error();

    document.getElementById('load_from_device').disabled = true;

    try {
        const pb = await pb_types_promise;
        const message = pb.Config.decode(await read_blob(BLOB_CONFIG));
        const loaded_config = config_from_pb(message, pb);
        const hardware = await read_hardware(device, device_info);
        config = loaded_config;
        set_ui_state();
        if (device != null) {  // it could have been disconnected in the meantime
            show_hardware(hardware);
        }
        validate_ui_expressions();
    } catch (e) {
        display_error(e);
    }

    if (device != null) {
        document.getElementById('load_from_device').disabled = false;
    }

    busy = false;
}

async function save_to_device() {
    if (device == null) {
        return;
    }

    if (busy) {
        return;
    }
    busy = true;

    clear_error();

    document.getElementById('save_to_device').disabled = true;
    if (save_to_device_checkmark_timeout_id != null) {
        clearTimeout(save_to_device_checkmark_timeout_id);
    }
    document.getElementById('save_to_device_checkmark').classList.add('d-none');

    try {
        const pb = await pb_types_promise;
        const message = pb.Config.create(config_to_pb(config));
        for (const [list, what, max] of [
            [message.macros, 'macros', max_macros()],
            [message.expressions, 'expressions', max_expressions()]]) {
            if (list.some((item) => item.index >= max)) {
                throw new Error('The device can have up to ' + max + ' ' + what + '.');
            }
        }
        // First, so that if the device rejects these, nothing has been saved yet.
        const hardware = changed_hardware();
        if (hardware !== null) {
            await write_hardware(device, hardware);
        }
        await write_blob(BLOB_CONFIG, pb.Config.encode(message).finish(), true);

        document.getElementById('save_to_device_checkmark').classList.remove('d-none');
        save_to_device_checkmark_timeout_id = setTimeout(() => {
            document.getElementById('save_to_device_checkmark').classList.add('d-none');
            save_to_device_checkmark_timeout_id = null;
        }, 3000);
    } catch (e) {
        if ((e instanceof pbdev.StatusError) && (e.status == STATUS_DECODE_ERROR) &&
            (config['our_descriptor_number'] == CUSTOM_DESCRIPTOR_NUMBER)) {
            display_error(e.message + ' Check the custom report descriptor: input reports can be at most 64 bytes (including the report ID), report counts at most 1024, report sizes at most 32 bits, usage ranges at most 4096 usages, and if any report has an ID, they all need one.');
        } else {
            display_error(e);
        }
    }

    if (device != null) {
        document.getElementById('save_to_device').disabled = false;
    }

    busy = false;
}

function hex(value, digits) {
    return '0x' + (value >>> 0).toString(16).padStart(digits, '0');
}

// Usages can say which top-level collection they're in: then they're "0x" + collection
// (usage page << 16 | usage) + usage, 16 hex digits. With the usual 8 digits it's any
// collection. That's how the UI keeps them; JSON files and expressions have them as
// usage_text(): collection page:id:usage page:id, or page:id without a collection.
const USAGE_TEXT_RE = /^[0-9a-f]{1,4}:[0-9a-f]{1,4}(:[0-9a-f]{1,4}:[0-9a-f]{1,4})?$/i;
const USAGE_HEX_RE = /^0x[0-9a-f]{1,16}$/i;

function is_usage(text) {
    return USAGE_TEXT_RE.test(text) || USAGE_HEX_RE.test(text);
}

function split_usage(usage) {
    if (USAGE_TEXT_RE.test(usage)) {
        const parts = usage.split(':').map((x) => parseInt(x, 16));
        const join = (page, id) => ((page << 16) | id) >>> 0;
        return (parts.length == 4) ?
            { tlc: join(parts[0], parts[1]), usage: join(parts[2], parts[3]) } :
            { tlc: 0, usage: join(parts[0], parts[1]) };
    }
    const digits = String(usage).replace(/^0x/i, '');
    if (digits.length > 8) {
        return { tlc: parseInt(digits.slice(0, -8), 16) >>> 0, usage: parseInt(digits.slice(-8), 16) >>> 0 };
    }
    return { tlc: 0, usage: parseInt(digits, 16) >>> 0 };
}

// Our own made-up usages (layers, macros, expressions, GPIO pins, registers, D-pad, ...) are in a
// top-level collection of our own.
const REMAPPER_TLC = 0xfff00001;

function is_remapper_usage(usage) {
    const u = split_usage(usage).usage;
    return (u >= 0xfff10000) && (u < 0xfffa0000);
}

function join_usage(tlc, usage) {
    return (tlc ? hex(tlc, 8) + (usage >>> 0).toString(16).padStart(8, '0') : hex(usage, 8));
}

// Which input labels (0 = mouse, 1 = gamepad) a usage in a top-level collection gets.
// Usages without a collection get whatever the input labels setting says.
function tlc_input_labels(tlc) {
    switch (tlc) {
        case 0x00010001:
        case 0x00010002:
            return 0;
        case 0x00010004:
        case 0x00010005:
        case 0x00010008:
            return 1;
        default:
            return config['input_labels'];
    }
}

// Value of an optional field, or the default if it's absent from the message.
function optional_field(message, field, default_value) {
    return Object.prototype.hasOwnProperty.call(message, field) ? message[field] : default_value;
}

// Config message -> the config object the UI and JSON files use.
function config_from_pb(c, pb) {
    if (optional_field(c, 'config_version', 19) > CONFIG_VERSION) {
        throw new Error('The configuration on the device is from a newer version of HID Remapper. Use a newer version of the configuration tool.');
    }
    const push = pb.ExprOp.values.PUSH;
    const push_hex = pb.ExprOp.values.PUSH_HEX;
    const push_usage = pb.ExprOp.values.PUSH_USAGE;
    const comment_op = pb.ExprOp.values.COMMENT;

    let macros = [];
    for (const macro of c.macros) {
        if (macro.index < MAX_NUMBERED) {
            pad(macros, macro.index + 1, empty_macro);
            macros[macro.index] = {
                'entry_duration': macro.entry_duration + 1,
                'repeating': macro.repeating,
                'entries': macro.entries.map((entry) =>
                    entry.usages.map((usage, i) => join_macro_item(
                        join_usage(entry.collections?.[i] ?? 0, usage), entry.values?.[i] ?? DEFAULT_MACRO_VALUE))),
            };
        }
    }

    let expressions = [];
    for (const expression of c.expressions) {
        if (expression.index >= MAX_NUMBERED) {
            continue;
        }
        pad(expressions, expression.index + 1, () => '');
        let operand = 0;
        let usage_operand = 0;
        let comment = 0;
        expressions[expression.index] = expression.ops.map((op) => {
            if (op == push) {
                return (expression.operands[operand++] | 0).toString();
            }
            if ((op == push_hex) || (op == push_usage)) {
                const collection = expression.operand_collections?.[usage_operand++] ?? 0;
                const usage = join_usage(collection, expression.operands[operand++]);
                return (op == push_usage) ? usage_text(usage) : usage;
            }
            if (op == comment_op) {
                return '/*' + (expression.comments[comment++] ?? '').replaceAll('*/', '* /') + '*/';
            }
            return opcodes[op].toLowerCase();
        }).join(' ');
    }

    return {
        'version': CONFIG_VERSION,
        'unmapped_passthrough_layers': mask_to_layer_list(optional_field(c, 'unmapped_passthrough_layer_mask', DEFAULT_UNMAPPED_PASSTHROUGH_LAYER_MASK)),
        'partial_scroll_timeout': optional_field(c, 'partial_scroll_timeout_us', DEFAULT_PARTIAL_SCROLL_TIMEOUT),
        'tap_hold_threshold': optional_field(c, 'tap_hold_threshold_us', DEFAULT_TAP_HOLD_THRESHOLD),
        'gpio_debounce_time_ms': optional_field(c, 'gpio_debounce_time_ms', DEFAULT_GPIO_DEBOUNCE_TIME),
        'interval_override': optional_field(c, 'interval_override', 0),
        'our_descriptor_number': optional_field(c, 'our_descriptor_number', 0),
        'boot_protocol': optional_field(c, 'boot_protocol', BOOT_PROTOCOL_KEYBOARD),
        'ignore_auth_dev_inputs': optional_field(c, 'ignore_auth_dev_inputs', false),
        'gpio_output_mode': optional_field(c, 'gpio_output_mode', 0),
        'input_labels': config['input_labels'],  // a UI setting, not stored on the device
        'normalize_gamepad_inputs': optional_field(c, 'normalize_gamepad_inputs', true),
        'force_high_resolution_scroll': optional_field(c, 'force_high_resolution_scroll', false),
        'lock_configuration': optional_field(c, 'lock_configuration', false),
        'custom_descriptor': format_descriptor(c.custom_descriptor),
        'custom_vendor_id': hex(optional_field(c, 'custom_vendor_id', 0), 4),
        'custom_product_id': hex(optional_field(c, 'custom_product_id', 0), 4),
        'mappings': c.mappings.map((m) => ({
            'target_usage': join_usage(optional_field(m, 'target_collection', 0), m.target_usage),
            'source_usage': join_usage(optional_field(m, 'source_collection', 0), m.source_usage),
            'scaling': optional_field(m, 'scaling', DEFAULT_SCALING),
            'layers': mask_to_layer_list(m.layer_mask),
            'sticky': m.sticky,
            'tap': m.tap,
            'hold': m.hold,
            'source_port': port_path_to_string(m.source_port),
            'target_port': port_path_to_string(m.target_port),
        })),
        'macros': macros,
        'expressions': expressions,
        'quirks': c.quirks.map((q) => ({
            'vendor_id': hex(q.vendor_id, 4),
            'product_id': hex(q.product_id, 4),
            'interface': q.interface,
            'report_id': q.report_id,
            'usage': join_usage(optional_field(q, 'collection', 0), q.usage),
            'bitpos': q.bitpos,
            'size': q.size,
            'relative': q.relative,
            'signed': q.is_signed,
        })),
    };
}

// The config object the UI and JSON files use -> Config message properties.
function config_to_pb(cfg) {
    return {
        'config_version': CONFIG_VERSION,
        'mappings': cfg['mappings'].map((m) => {
            const source = split_usage(m['source_usage']);
            const target = split_usage(m['target_usage']);
            let mapping = {
                'source_usage': source.usage,
                'target_usage': target.usage,
                'layer_mask': layer_list_to_mask(m['layers']),
                'sticky': m['sticky'],
                'tap': m['tap'],
                'hold': m['hold'],
                'source_port': port_string_to_path(m['source_port']),
                'target_port': port_string_to_path(m['target_port']),
            };
            if (m['scaling'] != DEFAULT_SCALING) {
                mapping['scaling'] = m['scaling'];
            }
            if (source.tlc != 0) {
                mapping['source_collection'] = source.tlc;
            }
            if (target.tlc != 0) {
                mapping['target_collection'] = target.tlc;
            }
            return mapping;
        }),
        'macros': cfg['macros']
            .map((macro, i) => ({
                'index': i,
                'entry_duration': macro['entry_duration'] - 1,
                'repeating': macro['repeating'],
                'entries': macro['entries'].map((entry) => {
                    const values = entry.map((item) => split_macro_item(item).value);
                    const items = entry.map((item) => split_usage(split_macro_item(item).usage));
                    const macro_entry = { 'usages': items.map((item) => item.usage) };
                    if (items.some((item) => item.tlc != 0)) {
                        macro_entry['collections'] = items.map((item) => item.tlc);
                    }
                    if (values.some((value) => value != DEFAULT_MACRO_VALUE)) {
                        macro_entry['values'] = values;
                    }
                    return macro_entry;
                }),
            }))
            .filter((macro) => macro['entries'].length > 0),
        'expressions': cfg['expressions']
            .map((expr, i) => {
                const elems = expr_to_elems(expr);
                const expression = {
                    'index': i,
                    'ops': elems.map((elem) => elem[0]),
                    'operands': elems
                        .filter((elem) => [ops['PUSH'], ops['PUSH_HEX'], ops['PUSH_USAGE']].includes(elem[0]))
                        .map((elem) => elem[1] >>> 0),
                    'comments': elems
                        .filter((elem) => elem[0] == ops['COMMENT'])
                        .map((elem) => elem[1]),
                };
                const collections = elems.filter((elem) => [ops['PUSH_HEX'], ops['PUSH_USAGE']].includes(elem[0])).map((elem) => elem[2] ?? 0);
                if (collections.some((c) => c != 0)) {
                    expression['operand_collections'] = collections;
                }
                return expression;
            })
            .filter((expression) => expression['ops'].length > 0),
        'quirks': cfg['quirks'].map((q) => {
            const usage = split_usage(q['usage']);
            const quirk = {
                'vendor_id': parseInt(q['vendor_id'], 16),
                'product_id': parseInt(q['product_id'], 16),
                'interface': q['interface'],
                'report_id': q['report_id'],
                'usage': usage.usage,
                'bitpos': q['bitpos'],
                'size': q['size'],
                'relative': q['relative'],
                'is_signed': q['signed'],
            };
            if (usage.tlc != 0) {
                quirk['collection'] = usage.tlc;
            }
            return quirk;
        }),
        'unmapped_passthrough_layer_mask': layer_list_to_mask(cfg['unmapped_passthrough_layers']),
        'partial_scroll_timeout_us': cfg['partial_scroll_timeout'],
        'tap_hold_threshold_us': cfg['tap_hold_threshold'],
        'gpio_debounce_time_ms': cfg['gpio_debounce_time_ms'],
        'interval_override': cfg['interval_override'],
        'our_descriptor_number': cfg['our_descriptor_number'],
        'boot_protocol': cfg['boot_protocol'],
        'ignore_auth_dev_inputs': cfg['ignore_auth_dev_inputs'],
        'gpio_output_mode': cfg['gpio_output_mode'],
        'normalize_gamepad_inputs': cfg['normalize_gamepad_inputs'],
        'force_high_resolution_scroll': cfg['force_high_resolution_scroll'] ?? false,
        'lock_configuration': cfg['lock_configuration'] ?? false,
        'custom_descriptor': Uint8Array.from(parse_descriptor_text(cfg['custom_descriptor'] ?? '')),
        'custom_vendor_id': parseInt(cfg['custom_vendor_id'] ?? '0', 16),
        'custom_product_id': parseInt(cfg['custom_product_id'] ?? '0', 16),
    };
}

function expand_usage_ranges(ranges) {
    const usage_set = new Set();
    for (const range of ranges) {
        for (let k = 0; k < range.count; k++) {
            const u = hex(range.usage + k, 8);
            if (!ignored_usages.has(u)) {
                usage_set.add(join_usage(optional_field(range, 'collection', 0), range.usage + k));
            }
        }
    }
    const usages_ = Array.from(usage_set);
    usages_.sort();
    return usages_;
}

async function read_device_info() {
    const pb = await pb_types_promise;
    return pb.DeviceInfo.decode(await read_blob(BLOB_DEVICE_INFO));
}

async function get_usages_from_device() {
    device_info = await read_device_info();
    extra_usages['target'] = expand_usage_ranges(device_info.our_usages);
    extra_usages['source'] = expand_usage_ranges(device_info.their_usages);
    show_connected_devices();
    update_add_buttons();
}

function set_config_ui_state() {
    document.getElementById('partial_scroll_timeout_input').value = Math.round(config['partial_scroll_timeout'] / 1000);
    document.getElementById('tap_hold_threshold_input').value = Math.round(config['tap_hold_threshold'] / 1000);
    document.getElementById('gpio_debounce_time_input').value = config['gpio_debounce_time_ms'];
    for (let i = 0; i < NLAYERS; i++) {
        document.getElementById('unmapped_passthrough_checkbox' + i).checked =
            config['unmapped_passthrough_layers'].includes(i);
    }
    document.getElementById('interval_override_dropdown').value = config['interval_override'];
    document.getElementById('our_descriptor_number_dropdown').value = config['our_descriptor_number'];
    document.getElementById('boot_protocol_dropdown').value = config['boot_protocol'];
    document.getElementById('ignore_auth_dev_inputs_checkbox').checked = config['ignore_auth_dev_inputs'];
    document.getElementById('gpio_output_mode_dropdown').value = config['gpio_output_mode'];
    document.getElementById('input_labels_dropdown').value = config['input_labels'];
    document.getElementById('normalize_gamepad_inputs_checkbox').checked = config['normalize_gamepad_inputs'];
    document.getElementById('force_high_resolution_scroll_checkbox').checked = config['force_high_resolution_scroll'] ?? false;
    document.getElementById('lock_configuration_checkbox').checked = config['lock_configuration'] ?? false;
    update_lock_configuration_warning();
    document.getElementById('custom_descriptor_settings').classList.toggle('d-none', config['our_descriptor_number'] != CUSTOM_DESCRIPTOR_NUMBER);
    document.getElementById('custom_descriptor_input').value = config['custom_descriptor'] ?? '';
    document.getElementById('custom_vendor_id_input').value = config['custom_vendor_id'] ?? '0x0000';
    document.getElementById('custom_product_id_input').value = config['custom_product_id'] ?? '0x0000';
    show_custom_descriptor_status();
}

// Hex bytes, as in "05 01 09 02" or "0x05, 0x01, // Usage Page (...)":
// // and /* */ comments are ignored, so descriptors can be pasted from C
// source or from descriptor tools' output.
function parse_descriptor_text(text) {
    const without_comments = text.replace(/\/\*[\s\S]*?\*\//g, ' ').replace(/\/\/[^\n]*/g, ' ');
    const tokens = without_comments.split(/[\s,]+/).filter((x) => x.length > 0);
    return tokens.map((token) => {
        if (!/^(0x)?[0-9a-f]{1,2}$/i.test(token)) {
            throw new Error('"' + token + '" is not a hex byte.');
        }
        return parseInt(token.replace(/^0x/i, ''), 16);
    });
}

function format_descriptor(bytes) {
    let lines = [];
    for (let i = 0; i < bytes.length; i += 16) {
        lines.push(Array.from(bytes.slice(i, i + 16)).map((b) => b.toString(16).padStart(2, '0').toUpperCase()).join(' '));
    }
    return lines.join('\n');
}

function show_custom_descriptor_status() {
    const status = document.getElementById('custom_descriptor_status');
    try {
        const bytes = parse_descriptor_text(config['custom_descriptor'] ?? '');
        status.innerText = bytes.length + ' bytes' + (bytes.length > CUSTOM_DESCRIPTOR_MAX_SIZE ? ' (too long, at most ' + CUSTOM_DESCRIPTOR_MAX_SIZE + ')' : '') + '.';
        status.classList.toggle('text-danger', bytes.length > CUSTOM_DESCRIPTOR_MAX_SIZE);
    } catch (e) {
        status.innerText = e.message;
        status.classList.add('text-danger');
    }
}

function custom_descriptor_oninput() {
    config['custom_descriptor'] = document.getElementById('custom_descriptor_input').value;
    show_custom_descriptor_status();
}

function custom_id_onchange(field) {
    return function () {
        const element = document.getElementById(field + '_input');
        const value = parseInt(element.value, 16);
        if (Number.isInteger(value) && (value >= 0) && (value <= 0xFFFF)) {
            config[field] = hex(value, 4);
        }
        element.value = config[field];
    };
}

function set_mappings_ui_state() {
    clear_children(document.getElementById('mappings'));
    for (const mapping of config['mappings']) {
        add_mapping(mapping);
    }
}

function set_macros_ui_state() {
    set_macro_count(config['macros'].length);

    let macro_i = 0;
    for (const macro of config['macros']) {
        const macro_element = document.getElementById('macro_' + macro_i);
        macro_element.querySelector('.macro_entry_duration_input').value = macro['entry_duration'];
        macro_element.querySelector('.macro_repeating_checkbox').checked = macro['repeating'];
        const macro_entries = macro_element.querySelector('.macro_entries');
        clear_children(macro_entries);
        for (const entry of macro['entries']) {
            const entry_element = add_macro_entry(macro_element);
            for (const item of entry) {
                const item_element = add_macro_item(entry_element);
                const usage_button_element = item_element.querySelector('.macro_item_usage');
                set_macro_item_button(usage_button_element, item);
            }
            if (entry.length == 0) {
                add_macro_item(entry_element);
            }
        }

        macro_i++;
    }
    set_macro_previews();
}

function set_macro_previews() {
    const problems = macro_problems(config['macros']);
    for (let i = 0; i < config['macros'].length; i++) {
        const macro_element = document.getElementById('macro_' + i);
        const preview = Array.from(macro_element.querySelectorAll('.macro_entry'),
            (entry_element) => Array.from(entry_element.querySelectorAll('.macro_item_usage .button_label'),
                (item_element) => item_element.innerText == "Nothing" ? "∅" : item_element.innerText
            ).join('+')).join(', ');
        const preview_element = macro_element.querySelector('.macro_preview');
        const problem = problems[i] && ('Invalid: ' + problems[i]);
        preview_element.innerText = problem ?? preview;
        preview_element.classList.toggle('text-muted', !problem);
        preview_element.classList.toggle('text-danger', !!problem);
        const problem_element = macro_element.querySelector('.macro_problem');
        problem_element.innerText = problem ?? '';
        problem_element.classList.toggle('d-none', !problem);
    }
}

// A step can reference another macro, which is played in its place. The firmware ignores
// macros that would never end, ones with a step that references more than one macro and
// ones that reference a macro like that. Returns why for each macro, or null.
function macro_problems(macros) {
    const references = (entry) => entry
        .map((item) => split_usage(split_macro_item(item).usage))
        .filter(({ tlc, usage }) => ((usage & 0xFFFF0000) >>> 0 == MACRO_USAGE_PAGE) &&
            ((tlc == 0) || (tlc == REMAPPER_TLC)) && ((usage & 0xFFFF) != 0))
        .map(({ usage }) => (usage & 0xFFFF) - 1);
    const CHECKING = 1;
    const CHECKED = 2;
    const state = macros.map(() => 0);
    const problems = macros.map(() => null);
    const check = (i) => {
        state[i] = CHECKING;
        for (const entry of macros[i]['entries']) {
            const refs = references(entry);
            if (refs.length > 1) {
                problems[i] ??= 'a step references more than one macro';
            }
            for (const j of refs) {
                if (j >= macros.length) {
                    continue;
                }
                if (state[j] == CHECKING) {
                    problems[i] ??= 'infinite loop';
                    continue;
                }
                if (state[j] != CHECKED) {
                    check(j);
                }
                if (problems[j]) {
                    problems[i] ??= 'references Macro ' + (j + 1);
                }
            }
        }
        state[i] = CHECKED;
    };
    for (let i = 0; i < macros.length; i++) {
        if (state[i] != CHECKED) {
            check(i);
        }
    }
    return problems;
}

function set_expressions_ui_state() {
    const json_to_ui = function (op) {
        if (USAGE_HEX_RE.test(op)) {
            return op;
        }
        if (USAGE_TEXT_RE.test(op)) {
            return usage_text(op);
        }
        if (/^[0-9-]/.test(op)) {
            return (parseInt(op, 10) / 1000).toString();
        }
        if (op.toLowerCase() == 'eol') {
            return '\n';
        }
        return op;
    }

    set_expression_count(config['expressions'].length);

    let expr_i = 0;
    for (const expr of config['expressions']) {
        const expression_input = document.getElementById('expression_' + expr_i).querySelector('.expression_input');
        const expression_text = [...expr.matchAll(expr_re).map(x => x[1] + x[2].split(/\s+/).map(json_to_ui).join(' ').replace(/( )?\n /g, '\n'))].join('');
        expression_input.value = expression_text;

        const eols = expression_text.match(/\n/g);
        // This doesn't take wrapped lines into consideration.
        expression_input.rows = eols == null ? 1 : eols.length + 1;

        expr_i++;
    }
}

function set_ui_state() {
    if (config['version'] == 3) {
        config['unmapped_passthrough_layers'] = config['unmapped_passthrough'] ? [0] : [];
        delete config['unmapped_passthrough'];
        for (const mapping of config['mappings']) {
            mapping['layers'] = [mapping['layer']];
            delete mapping['layer'];
        }
        config['macros'] = [[], [], [], [], [], [], [], []];
    }
    if (config['version'] < 5) {
        for (const mapping of config['mappings']) {
            mapping['tap'] = false;
            mapping['hold'] = false;
        }
        config['tap_hold_threshold'] = DEFAULT_TAP_HOLD_THRESHOLD;
    }
    if (config['version'] < 6) {
        config['expressions'] = ['', '', '', '', '', '', '', ''];
    }
    if (config['version'] < 7) {
        config['gpio_debounce_time_ms'] = DEFAULT_GPIO_DEBOUNCE_TIME;
    }
    if (config['version'] < 9) {
        config['our_descriptor_number'] = 0;
        config['ignore_auth_dev_inputs'] = false;
    }
    if (config['version'] < 10) {
        config['macro_entry_duration'] = DEFAULT_MACRO_ENTRY_DURATION;
        config['gpio_output_mode'] = 0;
    }
    if (config['version'] < 11) {
        for (const mapping of config['mappings']) {
            mapping['source_port'] = 0;
            mapping['target_port'] = 0;
        }
    }
    if (config['version'] < 12) {
        config['quirks'] = [];
    }
    if (config['version'] < 16) {
        config['input_labels'] = 0;
    }
    if (config['version'] < 18) {
        // Normalize gamepad inputs defaults to true, but if we're loading a <18 config,
        // set it to false to preserve previous behavior.
        config['normalize_gamepad_inputs'] = false;
    }
    if (config['version'] < 19) {
        // There was no setting, the mouse and keyboard device types were boot keyboards.
        config['boot_protocol'] = default_boot_protocol(config['our_descriptor_number']);
        // Ports were a hub port number: a first level hub port on root port 1.
        for (const mapping of config['mappings']) {
            for (const field of ['source_port', 'target_port']) {
                const port = mapping[field];
                mapping[field] = (port > 0) ? '1.' + port + '.0.0' : ANY_PORT;
            }
        }
        // Usages didn't say which top-level collection they're in. With the built-in descriptors
        // that's clear for targets, and our own usages (layers, expressions, ...) are in ours.
        const as_target = (usage) => {
            const digits = hex(split_usage(usage).usage, 8);
            const tlc = target_tlc(config['our_descriptor_number'], digits);
            return tlc ? '0x' + tlc + digits.slice(2) : usage;
        };
        const as_source = (usage) => is_remapper_usage(usage) ? join_usage(REMAPPER_TLC, split_usage(usage).usage) : usage;
        for (const mapping of config['mappings']) {
            mapping['target_usage'] = as_target(mapping['target_usage']);
            mapping['source_usage'] = as_source(mapping['source_usage']);
        }
        // There was one step duration for all macros.
        config['macros'] = config['macros'].map((macro) => ({
            'entry_duration': config['macro_entry_duration'] ?? DEFAULT_MACRO_ENTRY_DURATION,
            'repeating': false,
            'entries': macro.map((entry) => entry.map(as_target)),
        }));
        delete config['macro_entry_duration'];
        config['expressions'] = config['expressions'].map((expr) =>
            expr.replace(/(^|\s)(0x[0-9a-f]{1,8})(?=\s|$)/gi, (match, space, usage) => space + as_source(usage)));
        // input_state was renamed input_state_raw and input_state_scaled took its name
        // (likewise prev_input_state). Comments are left alone.
        config['expressions'] = config['expressions'].map((expr) =>
            expr.split(/(\/\*[\s\S]*?\*\/)/).map((part, i) => (i % 2) ? part :
                part.replace(/(^|\s)(prev_input_state|input_state)(_scaled)?(?=\s|$)/gi,
                    (match, space, op, scaled) => space + op + (scaled ? '' : '_raw'))).join(''));
    }
    if (config['version'] < CONFIG_VERSION) {
        config['version'] = CONFIG_VERSION;
    }

    pad(config['macros'], MIN_MACROS, empty_macro);
    pad(config['expressions'], MIN_EXPRESSIONS, () => '');

    set_config_ui_state();
    set_mappings_ui_state();
    set_macros_ui_state();
    set_expressions_ui_state();
    set_quirks_ui_state();
    setup_usages_modals();
}

// Ports are root port.hub port.second level hub port.interface (USB interface number + 1)
// in the UI and in files, and a 16-bit number (4 bits each) in the Config message.
// 0 as the root port or interface means all of them, 0 as both hub ports means any.
function port_string_to_path(port) {
    const parts = String(port).split('.').map((x) => parseInt(x, 10) || 0);
    while (parts.length < 4) {
        parts.push(0);
    }
    return ((parts[0] & 15) << 12) | ((parts[1] & 15) << 8) | ((parts[2] & 15) << 4) | (parts[3] & 15);
}

function port_path_parts(path) {
    return [(path >> 12) & 15, (path >> 8) & 15, (path >> 4) & 15, path & 15];
}

function port_path_to_string(path) {
    return port_path_parts(path).join('.');
}

// Mappings just show the (first level) hub port when that's all any of them say.
function ports_are_simple() {
    return config['mappings'].every((m) => ['source_port', 'target_port'].every((field) => {
        const path = port_string_to_path(m[field]);
        return ((path & 0xFF) == 0) && ((path >> 12) <= 1);
    }));
}

function port_badge_text(port, simple) {
    const path = port_string_to_path(port);
    if (simple) {
        return ((path >> 8) & 15) == 0 ? '' : String((path >> 8) & 15);
    }
    return path == 0 ? '' : port_path_to_string(path);
}

function set_port_badge(button_element, port, simple = ports_are_simple()) {
    const port_badge = button_element.querySelector('.hub_port_badge');
    const text = port_badge_text(port, simple);
    port_badge.innerText = text;
    port_badge.title = (port_string_to_path(port) == 0) ? '' : 'Port ' + port_path_to_string(port_string_to_path(port));
    port_badge.classList.toggle('d-none', text == '');
}

// Whether badges show just the hub port can change with one mapping's port.
function update_port_badges() {
    const simple = ports_are_simple();
    for (const row of document.getElementById('mappings').children) {
        if (row.mapping !== undefined) {
            set_port_badge(row.querySelector('.source_button'), row.mapping['source_port'], simple);
            set_port_badge(row.querySelector('.target_button'), row.mapping['target_port'], simple);
        }
    }
}

function add_mapping(mapping) {
    const template = document.getElementById("mapping_template");
    const container = document.getElementById("mappings");
    const clone = template.content.cloneNode(true).firstElementChild;
    clone.mapping = mapping;
    clone.querySelector(".delete_button").addEventListener("click", delete_mapping(mapping, clone));
    const sticky_checkbox = clone.querySelector(".sticky_checkbox");
    sticky_checkbox.checked = mapping['sticky'];
    sticky_checkbox.addEventListener("change", sticky_onclick(mapping, sticky_checkbox));
    const tap_checkbox = clone.querySelector(".tap_checkbox");
    tap_checkbox.checked = mapping['tap'];
    tap_checkbox.addEventListener("change", tap_onclick(mapping, tap_checkbox));
    const hold_checkbox = clone.querySelector(".hold_checkbox");
    hold_checkbox.checked = mapping['hold'];
    hold_checkbox.addEventListener("change", hold_onclick(mapping, hold_checkbox));
    const scaling_input = clone.querySelector(".scaling_input");
    scaling_input.value = mapping['scaling'] / 1000;
    scaling_input.addEventListener("input", scaling_onchange(mapping, scaling_input));
    for (let i = 0; i < NLAYERS; i++) {
        const layer_checkbox = clone.querySelector(".layer_checkbox" + i);
        layer_checkbox.checked = mapping['layers'].includes(i);
        layer_checkbox.addEventListener("change", layer_checkbox_onchange(mapping, layer_checkbox, i));
    }
    const source_button = clone.querySelector(".source_button");
    source_button.querySelector('.button_label').innerText =
        'source_name' in mapping ? mapping['source_name'] : readable_usage_name(mapping['source_usage']);
    source_button.setAttribute('data-hid-usage', mapping['source_usage']);
    source_button.title = usage_text(mapping['source_usage']);
    source_button.addEventListener("click", show_usage_modal(mapping, 'source', clone));
    set_port_badge(source_button, mapping['source_port']);
    const target_button = clone.querySelector(".target_button");
    target_button.querySelector('.button_label').innerText = readable_target_usage_name(mapping['target_usage']);
    target_button.setAttribute('data-hid-usage', mapping['target_usage']);
    target_button.title = usage_text(mapping['target_usage']);
    target_button.addEventListener("click", show_usage_modal(mapping, 'target', clone));
    set_port_badge(target_button, mapping['target_port']);
    container.appendChild(clone);
    set_forced_layers(mapping, clone);
    set_forced_flags(mapping, clone);
    if (modal_return_mapping === mapping) {
        modal_return_element = clone;
    }
}

// The UI keeps usages as hex (see split_usage()), JSON files have them as usage_text().
function convert_usages(cfg, convert) {
    const convert_if_usage = (usage) => is_usage(String(usage)) ? convert(String(usage)) : usage;
    for (const mapping of cfg['mappings'] ?? []) {
        mapping['source_usage'] = convert_if_usage(mapping['source_usage']);
        mapping['target_usage'] = convert_if_usage(mapping['target_usage']);
    }
    if (Array.isArray(cfg['macros'])) {
        const convert_item = (item) => {
            const { usage, value } = split_macro_item(String(item));
            return join_macro_item(convert_if_usage(usage), value);
        };
        const convert_entries = (entries) => entries.map((entry) => entry.map(convert_item));
        cfg['macros'] = cfg['macros'].map((macro) => Array.isArray(macro) ?
            convert_entries(macro) :  // older files
            { ...macro, 'entries': convert_entries(macro['entries']) });
    }
    for (const quirk of cfg['quirks'] ?? []) {
        quirk['usage'] = convert_if_usage(quirk['usage']);
    }
    return cfg;
}

function config_to_json(cfg) {
    return convert_usages(structuredClone(cfg), usage_text);
}

function config_from_json(cfg) {
    const as_hex = (usage) => {
        const split = split_usage(usage);
        return join_usage(split.tlc, split.usage);
    };
    return convert_usages(cfg, as_hex);
}

function download_json() {
    clear_error();
    let element = document.createElement('a');
    element.setAttribute('href', 'data:application/json,' + encodeURIComponent(JSON.stringify(config_to_json(config), null, 4)));
    element.setAttribute('download', 'hid-remapper-config.json');

    element.style.display = 'none';
    document.body.appendChild(element);

    element.click();

    document.body.removeChild(element);
}

function upload_json() {
    clear_error();
    document.getElementById("file_input").click();
}

async function restart_device() {
    if ((device == null) || busy) {
        return;
    }
    display_error("HID Remapper is restarting. Click \"Open device\" again when it's back.");
    await pb_command(pbdev.REBOOT);
}

async function flash_firmware() {
    display_error("HID Remapper should now be in firmware flashing mode. Copy UF2 file to the drive that appeared. If you don't want to flash new firmware at this time, just unplug and replug the device.");
    await pb_command(RESET_INTO_BOOTSEL);
}

async function pair_new_device() {
    await pb_command(PAIR_NEW_DEVICE);
}

async function clear_bonds() {
    await pb_command(CLEAR_BONDS);
}

function file_uploaded() {
    const reader = new FileReader();
    reader.onload = function (e) {
        try {
            const new_config = JSON.parse(e.target.result);
            check_json_version(new_config['version']);
            config = config_from_json(new_config);
            set_ui_state();
            validate_ui_expressions();
            switch_to_mappings_tab();
        } catch (e) {
            display_error(e);
        }
    };

    const file = document.getElementById("file_input").files[0];
    if (file !== undefined) {
        reader.readAsText(file);
    }

    document.getElementById("file_input").value = '';
}

// Legacy config protocol, only used to recognize older firmware and to send it
// to the bootloader.
async function send_legacy_command(command, version, dev = device) {
    let buffer = new ArrayBuffer(CONFIG_SIZE);
    let dataview = new DataView(buffer);
    dataview.setUint8(0, version);
    dataview.setUint8(1, command);
    dataview.setUint32(CONFIG_SIZE - 4, crc32(dataview, CONFIG_SIZE - 4), true);

    await dev.sendFeatureReport(REPORT_ID_CONFIG, buffer);
}

async function read_legacy_response_version() {
    let attempts_left = 10;
    let delay = 2;
    let data;
    while (true) {
        const data_with_report_id = await device.receiveFeatureReport(REPORT_ID_CONFIG);
        data = new DataView(data_with_report_id.buffer, 1);
        if (data.byteLength > 0) {
            break;
        } else {
            if ((--attempts_left) > 0) {
                await sleep(delay);
                delay *= 2;
                continue;
            }
            throw new Error('Error in read_legacy_response_version (given up retrying).');
        }
    }
    if (data.getUint32(CONFIG_SIZE - 4, true) != crc32(data, CONFIG_SIZE - 4)) {
        throw new Error('CRC error.');
    }
    return data.getUint8(0);
}

// Protobuf config protocol on the device we have open.

async function pb_command(command, payload) {
    return await pbdev.pb_command(device, command, payload);
}

async function pb_response(attempts) {
    return await pbdev.pb_response(device, attempts);
}

async function read_blob(blob) {
    return await pbdev.read_blob(device, blob);
}

async function write_blob(blob, data, persist) {
    return await pbdev.write_blob(device, blob, data, persist);
}

function clear_error() {
    document.getElementById("error").classList.add("d-none");
}

function display_error(message) {
    document.getElementById("error").innerText = message;
    document.getElementById("error").classList.remove("d-none");
}

function display_error_html(message) {
    document.getElementById("error").innerHTML = message;
    document.getElementById("error").classList.remove("d-none");
}

function check_json_version(config_version) {
    if (!Number.isInteger(config_version) || (config_version < 3) || (config_version > CONFIG_VERSION)) {
        throw new Error("Incompatible version.");
    }
}

// Sets outdated_device_version if it's older firmware that knows the legacy config protocol.
async function check_device_version() {
    outdated_device_version = null;
    // Firmware with the protobuf config protocol answers this. Older firmware
    // doesn't (or the browser refuses to send a report this long to it).
    let response = null;
    try {
        await pb_command(READ_BEGIN, Uint8Array.of(BLOB_DEVICE_INFO));
        response = await pb_response(6);
    } catch (e) {
        response = null;
    }

    if (response !== null) {
        device_info = await read_device_info();
        if (device_info.compat_version == SUPPORTED_COMPAT_VERSION) {
            return true;
        }
        display_error_html('<p>Incompatible version.</p><p class="mb-0">You might have a newer version of the firmware on your HID Remapper than this configuration tool was made for.</p>');
        return false;
    }

    // For versions <=3, this isn't a reliable way of checking the config version of the
    // device because it could be version X, ignore our GET_CONFIG call with version Y and
    // just happen to have Y at the right place in the buffer from some previous call done
    // by some other software.
    for (const version of [18, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2]) {
        await send_legacy_command(GET_CONFIG, version);
        const received_version = await read_legacy_response_version();
        if (received_version == version) {
            outdated_device_version = version;
            return false;
        }
    }

    display_error_html('<p>Incompatible version.</p><p class="mb-0">You might have a newer version of the firmware on your HID Remapper than this configuration tool was made for.</p>');
    return false;
}

function show_outdated_device_error() {
    const version = outdated_device_version;
    display_error_html('<p>Incompatible version (' + version + ').</p>' +
        '<p>Please consider upgrading your HID Remapper firmware to the <a href="https://github.com/jfedor2/hid-remapper/releases/latest">latest version</a>.</p>' +
        '<p>You can click "Flash firmware" below to put your device in firmware flashing mode. Please note if your mouse or keyboard are plugged into this device then they will stop working until you complete the upgrade.</p>' +
        '<p>If you don\'t want to update the firmware at this time, click <a href="v' + version + '/">here</a> for an older version of the configuration tool that should be compatible with your device.</p>' +
        '<button id="flash_outdated_firmware" type="button" class="btn btn-primary">Flash firmware</button>');
    document.getElementById("flash_outdated_firmware").addEventListener("click", flash_outdated_firmware);
}

async function flash_outdated_firmware() {
    if ((outdated_device == null) || busy) {
        return;
    }
    const dev = outdated_device;
    outdated_device = null;
    display_error("HID Remapper should now be in firmware flashing mode. Copy UF2 file to the drive that appeared. If you don't want to flash new firmware at this time, just unplug and replug the device.");
    await send_legacy_command(RESET_INTO_BOOTSEL, outdated_device_version, dev);
}

function clear_children(element) {
    while (element.firstChild) {
        element.removeChild(element.firstChild);
    }
}

function delete_mapping(mapping, element) {
    return function () {
        config['mappings'] = config['mappings'].filter(x => x !== mapping);
        document.getElementById("mappings").removeChild(element);
        update_port_badges();
        update_lock_configuration_warning();
    };
}

function sticky_onclick(mapping, element) {
    return function () {
        mapping['sticky'] = element.checked;
        set_forced_layers(mapping, element.closest(".mapping_container"));
    };
}

function tap_onclick(mapping, element) {
    return function () {
        mapping['tap'] = element.checked;
    };
}

function hold_onclick(mapping, element) {
    return function () {
        mapping['hold'] = element.checked;
    };
}

function scaling_onchange(mapping, element) {
    return function () {
        mapping['scaling'] = element.value === '' ? DEFAULT_SCALING : Math.round(parseFloat(element.value) * 1000);
    };
}

function layer_checkbox_onchange(mapping, element, layer) {
    return function () {
        if (element.checked) {
            if (!mapping['layers'].includes(layer)) {
                mapping['layers'].push(layer)
                mapping['layers'].sort();
            }
        } else {
            mapping['layers'] = mapping['layers'].filter((x) => x != layer);
        }
    };
}

function expression_onchange(i) {
    const ui_to_json = function (op) {
        if (op.startsWith('/*')) {
            return op;
        }
        if (USAGE_HEX_RE.test(op)) {
            return op.toLowerCase();
        }
        if (USAGE_TEXT_RE.test(op)) {
            return usage_text(op);
        }
        if (/^0x|:/i.test(op)) {
            throw new Error('Invalid expression: "' + op + '"');
        }
        if (/^[0-9-]/.test(op)) {
            const x = parseFloat(op);
            if (isNaN(x)) {
                throw new Error('Invalid expression: "' + op + '"');
            }
            return Math.round(x * 1000).toString();
        }
        if ((op.toUpperCase() in ops) && !['PUSH', 'PUSH_HEX', 'PUSH_USAGE', 'COMMENT'].includes(op.toUpperCase())) {
            return op.toLowerCase();
        }
        throw new Error('Invalid expression: "' + op + '"');
    }

    return function () {
        const expr_input = document.getElementById('expression_' + i).querySelector('.expression_input');
        try {
            config['expressions'][i] =
                [...expr_input.value.matchAll(expr_re).map(x => [
                    x[1],
                    ...x[2].replace(/\n/g, " eol ").split(/\s+/)
                ])].flat().filter((x) => (x.length > 0)).map(ui_to_json).join(' ');
            expr_input.classList.remove('is-invalid');
        } catch (e) {
            expr_input.classList.add('is-invalid');
            config['expressions'][i] = '';
        }
    }
}

function show_usage_modal(mapping_, source_or_target, element_) {
    return function () {
        // When set_mappings_ui_state() recreates the elements, it will update modal_return_element to
        // the correct element for the mapping we save in modal_return_mapping here.
        modal_return_mapping = mapping_;
        modal_return_element = element_;
        // XXX it would be better not to do this every time we show the modal
        const modal_element = document.getElementById(
            (source_or_target == 'source' ? 'source' : 'target') + '_usage_modal');
        const modal_ = source_or_target == 'source' ? source_modal : target_modal;
        update_numbered_usages(modal_element);
        modal_element.querySelectorAll('.usage_button').forEach((button) => {
            let clone = button.cloneNode(true);
            button.parentNode.replaceChild(clone, button); // to clear existing event listeners
            clone.addEventListener("click", function () {
                const mapping = modal_return_mapping;
                const element = (source_or_target == 'macro_item') ? modal_return_element :
                    modal_return_element.querySelector('.' + source_or_target + '_button');
                let usage = clone.getAttribute('data-hid-usage');
                if (mapping !== null) {
                    mapping[source_or_target + '_usage'] = usage;
                }
                if (source_or_target == "macro_item") {
                    set_macro_item_button(element, join_macro_item(usage, macro_value_input_value()));
                } else {
                    element.querySelector('.button_label').innerText =
                        source_or_target == "source" ? readable_usage_name(usage) : readable_target_usage_name(usage);
                    element.title = usage_text(usage);
                }

                if (source_or_target == "target") {
                    update_lock_configuration_warning();
                    set_forced_layers(mapping, element.closest(".mapping_container"));
                }

                if (source_or_target == "source") {
                    set_forced_flags(mapping, element.closest(".mapping_container"));
                }

                if (source_or_target == "macro_item") {
                    set_macros_config_from_ui_state();
                }

                modal_.hide();
            });
        });
        const hub_port_container = modal_element.querySelector('.hub_port_container');
        hub_port_container.querySelectorAll('.macro_value_inputs').forEach((x) => x.classList.toggle('d-none', source_or_target != "macro_item"));
        if (source_or_target == "macro_item") {
            hub_port_container.querySelectorAll('.hub_port_inputs').forEach((x) => x.classList.add('d-none'));
            const { usage, value } = split_macro_item(element_.getAttribute('data-macro-item'));
            const old_input = document.getElementById('macro_value_input');
            const value_input = old_input.cloneNode(true);
            old_input.parentElement.replaceChild(value_input, old_input); // to clear existing event listeners
            value_input.value = (value == DEFAULT_MACRO_VALUE) ? '' : value;
            value_input.addEventListener("input", function () {
                set_macro_item_button(element_, join_macro_item(usage, macro_value_input_value()));
                set_macros_config_from_ui_state();
            });
        } else {
            if (source_or_target == "target") {
                hub_port_container.querySelectorAll('.hub_port_inputs').forEach((x) => x.classList.remove('d-none'));
            }
            const parts = port_path_to_string(port_string_to_path(mapping_[source_or_target + '_port'])).split('.');
            const dropdowns = [...hub_port_container.querySelectorAll('.hub_port_dropdown')].map((dropdown) => {
                const clone = dropdown.cloneNode(true);
                dropdown.parentElement.replaceChild(clone, dropdown); // to clear existing event listeners
                return clone;
            });
            dropdowns.forEach((dropdown, i) => {
                dropdown.value = parts[i];
                dropdown.addEventListener("change", function () {
                    const mapping = modal_return_mapping;
                    mapping[source_or_target + '_port'] = dropdowns.map((d) => d.value).join('.');
                    update_port_badges();
                });
            });
        }
        modal_.show();
    };
}

// The usage lists have the first few macros, expressions and registers. Adds buttons
// for the rest of those in the config.
function update_numbered_usages(modal_element) {
    modal_element.querySelectorAll('.numbered_usage').forEach((button) => button.remove());
    const registers = Math.min(max_registers(), Math.max(MIN_REGISTERS, highest_register()));
    for (const [page, min, count] of [
        [MACRO_USAGE_PAGE, MIN_MACROS, config['macros'].length],
        [EXPR_USAGE_PAGE, MIN_EXPRESSIONS, config['expressions'].length],
        [REGISTER_USAGE_PAGE, MIN_REGISTERS, registers]]) {
        const usage = (n) => join_usage(0xFFF00001, (page | n) >>> 0);
        let last_button = modal_element.querySelector('.usage_button[data-hid-usage="' + usage(min) + '"]');
        if (last_button == null) {
            continue;  // not something that can be picked here
        }
        for (let n = min + 1; n <= count; n++) {
            const button = document.getElementById('usage_button_template').content.cloneNode(true).firstElementChild;
            button.classList.add('numbered_usage');
            button.innerText = readable_usage_name(usage(n));
            button.title = usage_text(usage(n));
            button.setAttribute('data-hid-usage', usage(n));
            last_button.after(button);
            last_button = button;
        }
    }
}

// The highest register number in mappings and right before store/recall in expressions.
function highest_register() {
    let highest = 0;
    for (const mapping of config['mappings']) {
        for (const usage of [mapping['source_usage'], mapping['target_usage']]) {
            const usage_int = split_usage(usage).usage;
            if (((usage_int & 0xFFFF0000) >>> 0) == REGISTER_USAGE_PAGE) {
                highest = Math.max(highest, usage_int & 0xFFFF);
            }
        }
    }
    for (const expr of config['expressions']) {
        for (const [, number] of expr.matchAll(/(\d+)\s+(?=store\b|recall\b)/gi)) {
            highest = Math.max(highest, Math.trunc(parseInt(number, 10) / 1000));
        }
    }
    return highest;
}

function add_empty_mapping(source_usage = '0x00000000') {
    let new_mapping = {
        'source_usage': source_usage,
        'target_usage': '0x00000000',
        'layers': [0],
        'sticky': false,
        'tap': false,
        'hold': false,
        'scaling': DEFAULT_SCALING,
        'source_port': ANY_PORT,
        'target_port': ANY_PORT,
    };
    config['mappings'].push(new_mapping);
    add_mapping(new_mapping);
}

function add_mapping_onclick() {
    add_empty_mapping();
}

function map_this_onclick(usage) {
    return function () {
        add_empty_mapping(usage);
        switch_to_mappings_tab();
        // XXX scroll to bottom and flash the mapping if we know how?
    }
}

function setup_usages_modals() {
    setup_usage_modal('source');
    setup_usage_modal('target');
}

function setup_usage_modal(source_or_target) {
    const modal_element = document.getElementById(source_or_target + '_usage_modal');
    let usage_classes = {
        'mouse': modal_element.querySelector('.mouse_usages'),
        'gamepad': modal_element.querySelector('.gamepad_usages'),
        'keyboard': modal_element.querySelector('.keyboard_usages'),
        'media': modal_element.querySelector('.media_usages'),
        'other': modal_element.querySelector('.other_usages'),
        'extra': modal_element.querySelector('.extra_usages'),
    };
    for (const [usage_class, element] of Object.entries(usage_classes)) {
        clear_children(element);
    }
    let template = document.getElementById('usage_button_template');
    const add_usage_buttons = (relevant_usages) => {
        for (const [usage, usage_def] of Object.entries(relevant_usages)) {
            let clone = template.content.cloneNode(true).firstElementChild;
            clone.innerText = usage_def['name'];
            clone.title = usage_text(usage);
            clone.setAttribute('data-hid-usage', usage);
            usage_classes[usage_def['class']].appendChild(clone);
        }
    }

    let known_usages;
    if (source_or_target == 'source') {
        // Mouse, gamepad and keyboard usages and our own in their top-level collections, media keys without one.
        const other_source_usages = Object.fromEntries(
            Object.entries(usages['source']).filter(([usage, def]) => (def['class'] != 'keyboard') && !is_remapper_usage(usage)));
        add_usage_buttons(other_source_usages);
        add_usage_buttons(usages['source_tlc']);
        known_usages = { ...usages['source_tlc'], ...other_source_usages };
    } else {
        add_usage_buttons(usages[config['our_descriptor_number']]);
        known_usages = usages[config['our_descriptor_number']];
    }

    for (const usage_ of extra_usages[source_or_target]) {
        if (!(usage_ in known_usages)) {
            let clone = template.content.cloneNode(true).firstElementChild;
            clone.innerText = readable_usage_name(usage_);
            clone.title = usage_text(usage_);
            clone.setAttribute('data-hid-usage', usage_);
            usage_classes['extra'].appendChild(clone);
        }
    }

    const search_box = modal_element.querySelector('.usage_search_box');
    search_box.addEventListener("keyup", usage_search_onchange(search_box));
    search_box.addEventListener("keydown", (e) => {
        if (e.key == 'Enter') {
            modal_element.querySelectorAll('.usage_button').forEach((usage_button) => {
                if (usage_button.hasAttribute('data-preferred-result')) {
                    usage_button.click();
                }
            });
        }
    });
    modal_element.addEventListener('show.bs.modal', () => {
        search_box.value = "";
        usage_search_onchange(search_box)();
    });
    modal_element.addEventListener('shown.bs.modal', () => {
        search_box.focus();
    });
}

// Makes sure there are at least this many items in the list.
function pad(list, length, make_item) {
    while (list.length < length) {
        list.push(make_item());
    }
}

function max_macros() {
    return device_info?.max_macros || DEFAULT_MAX_MACROS;
}

function max_expressions() {
    return device_info?.max_expressions || DEFAULT_MAX_EXPRESSIONS;
}

function max_registers() {
    return device_info?.max_registers || DEFAULT_MAX_REGISTERS;
}

function update_add_buttons() {
    document.getElementById('add_macro').disabled = (config['macros'].length >= max_macros());
    document.getElementById('add_expression').disabled = (config['expressions'].length >= max_expressions());
}

function add_macro_onclick() {
    if (config['macros'].length < max_macros()) {
        config['macros'].push(empty_macro());
        set_macro_count(config['macros'].length);
    }
}

function add_expression_onclick() {
    if (config['expressions'].length < max_expressions()) {
        config['expressions'].push('');
        set_expression_count(config['expressions'].length);
    }
}

function remove_extra_children(element, count) {
    while (element.children.length > count) {
        element.lastElementChild.remove();
    }
}

function set_macro_count(count) {
    update_add_buttons();
    const macros_container = document.getElementById('macros_container');
    let template = document.getElementById('macro_template');
    remove_extra_children(macros_container, count);
    for (let i = macros_container.children.length; i < count; i++) {
        let clone = template.content.cloneNode(true).firstElementChild;
        clone.id = 'macro_' + i;
        clone.querySelector('.accordion-button').setAttribute('data-bs-target', '#collapse_' + i);
        clone.querySelector('.accordion-button').querySelector('.macro_name').innerText = 'Macro ' + (i + 1);
        clone.querySelector('.accordion-collapse').id = 'collapse_' + i;
        for (const [name, control] of [['macro_entry_duration', 'input'], ['macro_repeating', 'checkbox']]) {
            const element = clone.querySelector('.' + name + '_' + control);
            element.id = name + '_' + control + i;
            element.addEventListener("change", set_macros_config_from_ui_state);
            clone.querySelector('.' + name + '_label').htmlFor = element.id;
        }
        const duration_input = clone.querySelector('.macro_entry_duration_input');
        duration_input.value = DEFAULT_MACRO_ENTRY_DURATION;
        duration_input.addEventListener("change", () => {
            duration_input.value = parse_macro_entry_duration(duration_input.value);
        });
        clone.querySelector('.add_macro_entry').addEventListener("click", () => {
            const entry_element = add_macro_entry(clone);
            add_macro_item(entry_element);
            set_macros_config_from_ui_state();
        });
        macros_container.appendChild(clone);
    }
}

function add_macro_entry(element) {
    const template = document.getElementById('macro_entry_template');
    const clone = template.content.cloneNode(true).firstElementChild;
    clone.querySelector('.add_macro_item').addEventListener("click", () => {
        add_macro_item(clone);
        set_macros_config_from_ui_state();
    });
    element.querySelector('.macro_entries').appendChild(clone);
    return clone;
}

function add_macro_item(element) {
    const template = document.getElementById('macro_item_template');
    const clone = template.content.cloneNode(true).firstElementChild;
    const button = clone.querySelector('.macro_item_usage');
    button.addEventListener("click", show_usage_modal(null, 'macro_item', button));
    clone.querySelector('.delete_macro_item').addEventListener("click", () => {
        delete_macro_item(clone);
        set_macros_config_from_ui_state();
    });
    element.insertBefore(clone, element.querySelector(".add_item_container"));
    return clone;
}

function delete_macro_item(element) {
    const parent = element.parentNode;
    parent.removeChild(element);
    if (parent.querySelectorAll('.macro_item').length == 0) {
        const macro_entry = parent.closest('.macro_entry');
        macro_entry.parentNode.removeChild(macro_entry);
    }
}

function set_macros_config_from_ui_state() {
    const nmacros = config['macros'].length;
    config['macros'] = [];
    for (let i = 0; i < nmacros; i++) {
        const macro_element = document.querySelector('#macro_' + i);
        let macro = {
            'entry_duration': parse_macro_entry_duration(macro_element.querySelector('.macro_entry_duration_input').value),
            'repeating': macro_element.querySelector('.macro_repeating_checkbox').checked,
            'entries': [],
        };
        for (const entry_element of macro_element.querySelectorAll('.macro_entry')) {
            let entry = [];
            for (const item_element of entry_element.querySelectorAll('.macro_item_usage')) {
                const item = item_element.getAttribute('data-macro-item');
                if (split_macro_item(item).usage != '0x00000000') {
                    entry.push(item);
                }
            }
            macro['entries'].push(entry);
        }
        config['macros'].push(macro);
    }

    set_macro_previews();
}

function set_expression_count(count) {
    update_add_buttons();
    const expr_container = document.getElementById('expressions_container');
    let template = document.getElementById('expression_template');
    remove_extra_children(expr_container, count);
    for (let i = expr_container.children.length; i < count; i++) {
        let clone = template.content.cloneNode(true).firstElementChild;
        clone.id = 'expression_' + i;
        clone.querySelector('.expression_label').innerText = 'Expression ' + (i + 1);
        clone.querySelector('.expression_input').addEventListener("input", expression_onchange(i));
        expr_container.appendChild(clone);
    }
}

function partial_scroll_timeout_onchange() {
    let value = document.getElementById('partial_scroll_timeout_input').value;
    if (value === '') {
        value = DEFAULT_PARTIAL_SCROLL_TIMEOUT;
    } else {
        value = Math.round(value * 1000);
    }
    config['partial_scroll_timeout'] = value;
}

function tap_hold_threshold_onchange() {
    let value = document.getElementById('tap_hold_threshold_input').value;
    if (value === '') {
        value = DEFAULT_TAP_HOLD_THRESHOLD;
    } else {
        value = Math.round(value * 1000);
    }
    config['tap_hold_threshold'] = value;
}

function gpio_debounce_time_onchange() {
    let value = parseInt(document.getElementById('gpio_debounce_time_input').value, 10);
    if (isNaN(value)) {
        value = DEFAULT_GPIO_DEBOUNCE_TIME;
    }
    config['gpio_debounce_time_ms'] = value;
}

function unmapped_passthrough_onchange() {
    config['unmapped_passthrough_layers'] = [];
    for (let i = 0; i < NLAYERS; i++) {
        if (document.getElementById("unmapped_passthrough_checkbox" + i).checked) {
            config['unmapped_passthrough_layers'].push(i);
        }
    }
}

function interval_override_onchange() {
    config['interval_override'] = parseInt(document.getElementById("interval_override_dropdown").value, 10);
}

function our_descriptor_number_onchange() {
    config['our_descriptor_number'] = parseInt(document.getElementById("our_descriptor_number_dropdown").value, 10);
    config['boot_protocol'] = default_boot_protocol(config['our_descriptor_number']);
    set_ui_state();
}

// The mouse and keyboard device types are boot keyboards unless the user says otherwise.
function default_boot_protocol(our_descriptor_number) {
    return (our_descriptor_number <= 1) ? BOOT_PROTOCOL_KEYBOARD : BOOT_PROTOCOL_NONE;
}

function boot_protocol_onchange() {
    config['boot_protocol'] = parseInt(document.getElementById("boot_protocol_dropdown").value, 10);
}

function gpio_output_mode_onchange() {
    config['gpio_output_mode'] = parseInt(document.getElementById("gpio_output_mode_dropdown").value, 10);
}

function ignore_auth_dev_inputs_onchange() {
    config['ignore_auth_dev_inputs'] = document.getElementById("ignore_auth_dev_inputs_checkbox").checked;
}

function lock_configuration_onchange() {
    config['lock_configuration'] = document.getElementById("lock_configuration_checkbox").checked;
    update_lock_configuration_warning();
}

// With the configuration locked and no mapping to unlock it, it can't be changed again.
function update_lock_configuration_warning() {
    const can_unlock = config['mappings'].some((mapping) => split_usage(mapping['target_usage']).usage == UNLOCK_CONFIG_USAGE);
    document.getElementById('lock_configuration_warning').classList.toggle('d-none', !config['lock_configuration'] || can_unlock);
}

function normalize_gamepad_inputs_onchange() {
    config['normalize_gamepad_inputs'] = document.getElementById("normalize_gamepad_inputs_checkbox").checked;
}

function force_high_resolution_scroll_onchange() {
    config['force_high_resolution_scroll'] = document.getElementById("force_high_resolution_scroll_checkbox").checked;
}

// Items in macros are usages, with "=" and a value if it's not 1.
function split_macro_item(item) {
    const [usage, value] = item.split('=');
    return { usage, value: parse_macro_value(value) };
}

function join_macro_item(usage, value) {
    return (value == DEFAULT_MACRO_VALUE) ? usage : (usage + '=' + value);
}

function parse_macro_value(text) {
    const value = parseInt(text, 10);
    return isNaN(value) ? DEFAULT_MACRO_VALUE : Math.min(Math.max(value, -MAX_MACRO_VALUE), MAX_MACRO_VALUE);
}

function macro_value_input_value() {
    return parse_macro_value(document.getElementById('macro_value_input').value);
}

function set_macro_item_button(button, item) {
    const { usage, value } = split_macro_item(item);
    const is_nothing = (usage == '0x00000000');
    button.querySelector('.button_label').innerText = is_nothing ? readable_target_usage_name(usage) :
        join_macro_item(readable_target_usage_name(usage), value);
    button.title = usage_text(usage);
    button.setAttribute('data-macro-item', item);
}

function empty_macro() {
    return {
        'entry_duration': DEFAULT_MACRO_ENTRY_DURATION,
        'repeating': false,
        'entries': [],
    };
}

function parse_macro_entry_duration(text) {
    const value = parseInt(text, 10);
    return isNaN(value) ? DEFAULT_MACRO_ENTRY_DURATION : Math.min(Math.max(value, 1), MAX_MACRO_ENTRY_DURATION);
}

function input_labels_onchange(element_id) {
    return function () {
        config['input_labels'] = parseInt(document.getElementById(element_id).value, 10);
        document.getElementById("input_labels_dropdown").value = config['input_labels'];
        set_mappings_ui_state();
        setup_usage_modal('source');
    }
}

function load_example(n) {
    config = structuredClone(examples[n]['config']);
    set_ui_state();
    validate_ui_expressions();
    switch_to_mappings_tab();
}

function setup_examples() {
    const element = document.getElementById("examples");
    const template = document.getElementById("example_template");
    for (let i = 0; i < examples.length; i++) {
        const clone = template.content.cloneNode(true).firstElementChild;
        const link = clone.querySelector('a');
        link.innerText = examples[i]['description'];
        link.addEventListener("click", () => load_example(i));
        element.appendChild(clone);
    }
}

function hid_on_disconnect(event) {
    if (event.device === device) {
        device = null;
        device_buttons_set_disabled_state(true);
        clear_hardware();
    }
    if (event.device === outdated_device) {
        outdated_device = null;
        const button = document.getElementById("flash_outdated_firmware");
        if (button != null) {
            button.disabled = true;
        }
    }
}

function device_buttons_set_disabled_state(state) {
    document.getElementById("load_from_device").disabled = state;
    document.getElementById("save_to_device").disabled = state;
    document.getElementById("flash_firmware").disabled = state;
    document.getElementById("restart_device").disabled = state;
    document.getElementById("pair_new_device").disabled = state;
    document.getElementById("clear_bonds").disabled = state;
}

async function device_feature_buttons_set_visibility() {
    const pb = await pb_types_promise;
    const features = new Set(device_info.features);
    const has = (feature) => features.has(pb.Feature.values[feature]);
    document.getElementById("pair_new_device_container").classList.toggle("d-none", !has("FEATURE_PAIRING"));
    document.getElementById("clear_bonds_container").classList.toggle("d-none", !has("FEATURE_PAIRING"));
}

function mask_to_layer_list(layer_mask) {
    let layers = [];
    for (let i = 0; i < NLAYERS; i++) {
        if ((layer_mask & (1 << i)) != 0) {
            layers.push(i);
        }
    }
    return layers;
}

function layer_list_to_mask(layers) {
    let layer_mask = 0;

    for (const layer of layers) {
        layer_mask |= (1 << layer);
    }

    return layer_mask;
}

// Usages without a name show as usage_text().
function readable_usage_name(usage, default_to_hex = true) {
    if (usage in usages['source_tlc']) {
        return usages['source_tlc'][usage]['name'];
    }
    const split = split_usage(usage);
    const name = (split.tlc != 0) ?
        base_usage_name(hex(split.usage, 8), tlc_input_labels(split.tlc)) :
        base_usage_name(usage, config['input_labels']);
    return name || (default_to_hex ? usage_text(usage) : '');
}

// "0x0001000500010035" -> "1:5:1:35" (collection page:id:usage page:id), "0x00090001" -> "9:1".
// How JSON files and expressions have usages.
function usage_text(usage) {
    const split = split_usage(usage);
    const halves = (x) => [x >>> 16, x & 0xFFFF].map((h) => h.toString(16));
    return [...(split.tlc != 0 ? halves(split.tlc) : []), ...halves(split.usage)].join(':');
}

function base_usage_name(usage, input_labels) {
    if (usage in usages['source_' + input_labels]) {
        return usages['source_' + input_labels][usage]['name'];
    }
    if (usage in usages['source']) {
        return usages['source'][usage]['name'];
    }
    if (usage in usages['source_extra']) {
        return usages['source_extra'][usage]['name'];
    }
    if (((usage & 0xFFFF0000) >>> 0) == BUTTON_USAGE_PAGE) {
        return 'Button ' + (usage & 0xFFFF);
    }
    const numbered = { [MACRO_USAGE_PAGE]: 'Macro', [EXPR_USAGE_PAGE]: 'Expression', [REGISTER_USAGE_PAGE]: 'Register' };
    if (((usage & 0xFFFF0000) >>> 0) in numbered) {
        return numbered[(usage & 0xFFFF0000) >>> 0] + ' ' + (usage & 0xFFFF);
    }
    if (((usage & 0xFFFF0000) >>> 0) == MIDI_USAGE_PAGE) {
        const status = (usage >> 8) & 0xF0;
        const channel = (usage >> 8) & 0x0F;
        const prefix = 'MIDI CH' + channel;
        switch (status) {
            case 0x90:
                return prefix + ' note ' + (usage & 0xFF);
            case 0xA0:
                return prefix + ' PKP ' + (usage & 0xFF);
            case 0xB0:
                return prefix + ' CC' + (usage & 0xFF);
            case 0xC0:
                return prefix + ' program';
            case 0xD0:
                return prefix + ' CP';
            case 0xE0:
                return prefix + ' PB';
        }
    }
    return '';
}

// Only the emulated device type's usages (and our own) get names, so that a target it
// doesn't have doesn't look like it would work. A custom descriptor's usages have the
// usual names.
function readable_target_usage_name(usage) {
    if (usage in usages[config['our_descriptor_number']]) {
        return usages[config['our_descriptor_number']][usage]['name'];
    }
    if ((config['our_descriptor_number'] == CUSTOM_DESCRIPTOR_NUMBER) || is_remapper_usage(usage)) {
        return readable_usage_name(usage);
    }
    return usage_text(usage);
}

function set_forced_layers(mapping, mapping_container) {
    for (let i = 0; i < NLAYERS; i++) {
        mapping_container.querySelector(".layer_checkbox" + i).disabled = false;
    }
    const usage_int = split_usage(mapping['target_usage']).usage;
    if (((usage_int & 0xFFFF0000) >>> 0) == LAYERS_USAGE_PAGE) {
        const layer = usage_int & 0xFFFF;
        const layer_checkbox = mapping_container.querySelector(".layer_checkbox" + layer);
        if (mapping['sticky']) {
            mapping['layers'] = mapping['layers'].filter((x) => x != layer);
            layer_checkbox.checked = false;
        } else {
            if (!mapping['layers'].includes(layer)) {
                mapping['layers'].push(layer)
                mapping['layers'].sort();
            }
            layer_checkbox.checked = true;
        }
        layer_checkbox.disabled = true;
    }
}

function set_forced_flags(mapping, mapping_container) {
    mapping_container.querySelector(".sticky_checkbox").disabled = false;
    mapping_container.querySelector(".tap_checkbox").disabled = false;
    mapping_container.querySelector(".hold_checkbox").disabled = false;
    const usage_int = split_usage(mapping['source_usage']).usage;
    if (((usage_int & 0xFFFF0000) >>> 0) == EXPR_USAGE_PAGE) {
        mapping_container.querySelector(".sticky_checkbox").checked = false;
        mapping_container.querySelector(".tap_checkbox").checked = false;
        mapping_container.querySelector(".hold_checkbox").checked = false;
        mapping_container.querySelector(".sticky_checkbox").disabled = true;
        mapping_container.querySelector(".tap_checkbox").disabled = true;
        mapping_container.querySelector(".hold_checkbox").disabled = true;
        mapping['sticky'] = false;
        mapping['tap'] = false;
        mapping['hold'] = false;
    }
}

function switch_to_mappings_tab() {
    bootstrap.Tab.getOrCreateInstance(document.getElementById("nav-mappings-tab")).show();
}

// Elements are [op], [op, value], [op, value, collection] or [COMMENT, text].
function expr_to_elems(expr) {
    const convert_elem = function (elem) {
        if (is_usage(elem)) {
            const usage = split_usage(elem);
            return [ops[USAGE_HEX_RE.test(elem) ? "PUSH_HEX" : "PUSH_USAGE"], usage.usage, usage.tlc];
        }
        if (/^[0-9-]/.test(elem)) {
            return [ops["PUSH"], parseInt(elem, 10)];
        }
        if ((elem.toUpperCase() in ops) && (elem.toUpperCase() != "COMMENT")) {
            return [ops[elem.toUpperCase()]];
        }
        throw new Error('Invalid expression: "' + elem + '"');
    }

    let elems = [];
    for (const [, comment, text] of expr.matchAll(expr_re)) {
        if (comment) {
            elems.push([ops["COMMENT"], comment.slice(2, -2)]);
        }
        elems.push(...text.split(/\s+/).filter((x) => (x.length > 0)).map(convert_elem));
    }
    return elems;
}

function validate_ui_expressions() {
    for (let i = 0; i < config['expressions'].length; i++) {
        expression_onchange(i)();
    }
}

// The items of a monitor report, see monitor_report_t in the firmware.
function decode_monitor_report(data) {
    let pos = 0;
    const varint = function () {
        let value = 0;
        let shift = 0;
        let byte;
        do {
            byte = data.getUint8(pos++);
            value |= (byte & 0x7F) << shift;
            shift += 7;
        } while (byte & 0x80);
        return value >>> 0;
    }

    let items = [];
    let port = 0;
    let tlc = 0;
    let page = 0;
    while (pos < data.byteLength) {
        const header = data.getUint8(pos++);
        const value_type = header & MONITOR_VALUE_MASK;
        if (value_type == MONITOR_END) {
            break;
        }
        if (header & MONITOR_HAS_PORT) {
            port = varint();
        }
        if (header & MONITOR_HAS_TLC) {
            const tlc_page = varint();
            tlc = ((tlc_page << 16) | varint()) >>> 0;
        }
        if (header & MONITOR_HAS_PAGE) {
            page = varint();
        }
        const usage = ((page << 16) | varint()) >>> 0;
        let value = (value_type == MONITOR_VALUE_1) ? 1 : 0;
        if (value_type == MONITOR_VALUE_FOLLOWS) {
            const zigzag = varint();
            value = (zigzag >>> 1) ^ -(zigzag & 1);
        }
        items.push({ tlc, usage, value, port });
    }
    return items;
}

function input_report_received(event) {
    if (event.reportId == REPORT_ID_MONITOR) {
        document.querySelectorAll('.monitor_row').forEach((element) => {
            element.classList.remove('bg-light');
        });
        for (const item of decode_monitor_report(event.data)) {
            if (item.usage != 0) {
                update_monitor_ui(join_usage(item.tlc, item.usage), item.value, item.port);
            }
        }
    }
    if (event.reportId == REPORT_ID_LOG) {
        const { text } = decode_log_report(event.data);
        add_to_log(text);
    }
}

// The message type (they're all 0 for now) and the text.
function decode_log_report(data) {
    const bytes = new Uint8Array(data.buffer, data.byteOffset + 1, data.byteLength - 1);
    const end = bytes.indexOf(0);
    return {
        type: data.getUint8(0),
        text: new TextDecoder().decode((end >= 0) ? bytes.subarray(0, end) : bytes),
    };
}

function add_to_log(text) {
    const element = document.getElementById('log');
    const at_bottom = element.scrollTop + element.clientHeight >= element.scrollHeight - 5;
    const lines = element.value.split('\n').slice(0, -1);  // the last one is empty
    lines.push(text);
    element.value = lines.slice(-MAX_LOG_LINES).join('\n') + '\n';
    if (at_bottom) {
        scroll_log_to_bottom();
    }
}

function scroll_log_to_bottom() {
    const element = document.getElementById('log');
    element.scrollTop = element.scrollHeight;
}

function update_monitor_ui(usage, value, port) {
    const element_id = 'monitor_usage_' + usage + '_' + port;
    let element = document.getElementById(element_id);
    if (element == null) {
        const template = document.getElementById("monitor_template");
        const container = document.getElementById("monitor_container");
        element = template.content.cloneNode(true).firstElementChild;
        element.querySelector('.monitor_usage .usage_label').innerText = usage_text(usage);
        const port_badge = element.querySelector('.monitor_usage .hub_port_badge');
        port_badge.innerText = port_path_to_string(port);
        if (port == 0) {
            port_badge.classList.add('d-none');
        } else {
            port_badge.classList.remove('d-none');
        }
        element.querySelector('.monitor_readable_name').innerText = readable_usage_name(usage, false);
        element.querySelector('.map_this_button').addEventListener("click", map_this_onclick(usage));
        element.id = element_id;
        container.appendChild(element);
    }

    document.getElementById('monitor_header').classList.remove('d-none');

    element.querySelector('.monitor_last_value').innerText = value;
    element.classList.add('bg-light');
    const key = usage + '_' + port;
    if (!(key in monitor_min_val) || (value < monitor_min_val[key])) {
        monitor_min_val[key] = value;
        element.querySelector('.monitor_min_value').innerText = value;
    }
    if (!(key in monitor_max_val) || (value > monitor_max_val[key])) {
        monitor_max_val[key] = value;
        element.querySelector('.monitor_max_value').innerText = value;
    }
}

function monitor_clear() {
    clear_children(document.getElementById("monitor_container"));
    document.getElementById('monitor_header').classList.add('d-none');
    monitor_min_val = {};
    monitor_max_val = {};
}

async function set_monitor_enabled(enabled) {
    monitor_enabled = enabled;
    if (device != null) {
        await pb_command(SET_MONITOR_ENABLED, Uint8Array.of(monitor_enabled ? 1 : 0));
    }
}

async function monitor_tab_shown(event) {
    await set_monitor_enabled(true);
    await refresh_connected_devices();
    connected_devices_timer = setInterval(refresh_connected_devices, 2000);
}

async function monitor_tab_hide(event) {
    clearInterval(connected_devices_timer);
    connected_devices_timer = null;
    await set_monitor_enabled(false);
}

function show_connected_devices() {
    const element = document.getElementById('connected_devices');
    element.replaceChildren();
    if ((device == null) || (device_info == null)) {
        return;
    }
    if (device_info.connected_devices.length == 0) {
        element.innerText = 'No devices connected.';
        return;
    }
    element.append('Connected devices: ');
    device_info.connected_devices.forEach((d, i) => {
        if (i > 0) {
            element.append(', ');
        }
        if (d.port != 0) {
            // root port.hub port.second level hub port (the interface varies)
            const port = port_path_parts(d.port).slice(0, 3).join('.');
            const badge = document.createElement('span');
            badge.className = 'badge bg-info rounded-pill me-1';
            badge.innerText = port;
            element.append(badge);
        }
        element.append(d.vendor_id.toString(16).padStart(4, '0') + ':' + d.product_id.toString(16).padStart(4, '0'));
    });
}

async function refresh_connected_devices() {
    if ((device == null) || busy) {
        return;
    }
    busy = true;
    try {
        device_info = await read_device_info();
    } catch (e) {
        // the next refresh will try again
    }
    busy = false;
    show_connected_devices();
}

function add_quirk(quirk) {
    const template = document.getElementById("quirk_template");
    const container = document.getElementById("quirks_container");
    const clone = template.content.cloneNode(true).firstElementChild;
    clone.querySelector(".delete_button").addEventListener("click", delete_quirk(quirk, clone));
    const vendor_id_input = clone.querySelector('.vendor_id_input');
    vendor_id_input.value = quirk['vendor_id'].replace(/^0[xX]/, '');
    vendor_id_input.addEventListener("change", quirk_hex_change('vendor_id', quirk, vendor_id_input));
    const product_id_input = clone.querySelector('.product_id_input');
    product_id_input.value = quirk['product_id'].replace(/^0[xX]/, '');
    product_id_input.addEventListener("change", quirk_hex_change('product_id', quirk, product_id_input));
    const interface_input = clone.querySelector('.interface_input');
    interface_input.value = quirk['interface'];
    interface_input.addEventListener("change", quirk_number_change('interface', quirk, interface_input));
    const report_id_input = clone.querySelector('.report_id_input');
    report_id_input.value = quirk['report_id'];
    report_id_input.addEventListener("change", quirk_number_change('report_id', quirk, report_id_input));
    const usage_input = clone.querySelector('.usage_input');
    // An empty one shows the user the whole syntax.
    const usage = split_usage(quirk['usage']);
    usage_input.value = ((usage.tlc == 0) && (usage.usage == 0)) ? '0:0:0:0' : usage_text(quirk['usage']);
    usage_input.addEventListener("change", quirk_usage_change(quirk, usage_input));
    const size_input = clone.querySelector('.size_input');
    size_input.value = quirk['size'];
    size_input.addEventListener("change", quirk_number_change('size', quirk, size_input));
    const bitpos_input = clone.querySelector('.bitpos_input');
    bitpos_input.value = quirk['bitpos'];
    bitpos_input.addEventListener("change", quirk_number_change('bitpos', quirk, bitpos_input));
    const relative_checkbox = clone.querySelector(".relative_checkbox");
    relative_checkbox.checked = quirk['relative'];
    relative_checkbox.id = 'relative_checkbox' + unique_id_counter++;
    relative_checkbox.addEventListener("change", quick_checkbox_onclick('relative', quirk, relative_checkbox));
    clone.querySelector(".relative_checkbox_label").htmlFor = relative_checkbox.id;
    const signed_checkbox = clone.querySelector(".signed_checkbox");
    signed_checkbox.checked = quirk['signed'];
    signed_checkbox.id = 'signed_checkbox' + unique_id_counter++;
    signed_checkbox.addEventListener("change", quick_checkbox_onclick('signed', quirk, signed_checkbox));
    clone.querySelector(".signed_checkbox_label").htmlFor = signed_checkbox.id;
    container.appendChild(clone);
}

function quirk_hex_change(field_name, quirk, element) {
    return function () {
        if (/^[0-9a-fA-F]+$/.test(element.value)) {
            element.classList.remove('is-invalid');
            quirk[field_name] = '0x' + element.value;
        } else {
            element.classList.add('is-invalid');
            quirk[field_name] = '0x0000';
        }
    };
}

function quirk_usage_change(quirk, element) {
    return function () {
        const text = element.value.trim();
        const valid = is_usage(text);
        element.classList.toggle('is-invalid', !valid);
        const split = split_usage(valid ? text : '0:0');
        quirk['usage'] = join_usage(split.tlc, split.usage);
    };
}

function quirk_number_change(field_name, quirk, element) {
    return function () {
        const value = parseInt(element.value, 10);
        if (isNaN(value)) {
            element.classList.add('is-invalid');
            quirk[field_name] = 0;
        } else {
            quirk[field_name] = value;
            element.classList.remove('is-invalid');
        }
    };
}

function quick_checkbox_onclick(field_name, quirk, element) {
    return function () {
        quirk[field_name] = element.checked;
    };
}

function add_empty_quirk() {
    let quirk = {
        "vendor_id": "0x0000",
        "product_id": "0x0000",
        "interface": 0,
        "report_id": 0,
        "usage": "0x00000000",
        "size": 0,
        "bitpos": 0,
        "relative": false,
        "signed": false
    };
    config['quirks'].push(quirk);
    add_quirk(quirk);
}

function delete_quirk(quirk, element) {
    return function () {
        config['quirks'] = config['quirks'].filter(x => x !== quirk);
        document.getElementById("quirks_container").removeChild(element);
    };
}

function set_quirks_ui_state() {
    clear_children(document.getElementById('quirks_container'));
    for (const quirk of config['quirks']) {
        add_quirk(quirk);
    }
}

function comparison_function(fields) {
    return (a, b) => {
        for (const field of fields) {
            if (a[field] < b[field]) {
                return -1;
            }
            if (a[field] > b[field]) {
                return 1;
            }
        }
        return 0;
    };
}

function sort_by(fields) {
    return (e) => {
        e.preventDefault();
        config['mappings'].sort(comparison_function(fields));
        set_mappings_ui_state();
    };
}

function usage_search_onchange(element) {
    return () => {
        const query = element.value.toLowerCase().replaceAll(" ", "");
        const modal_element = element.closest('.modal');
        let exact_match = null;
        let last_match = null;
        let hits = 0;
        modal_element.querySelectorAll('.usage_button').forEach((usage_button) => {
            const label = usage_button.innerText.toLowerCase().replaceAll(" ", "");
            // Usage codes as in the config find them too, with or without the collection.
            const code = (usage_button.getAttribute('data-hid-usage') || '').toLowerCase();
            const codes = query.startsWith('0x') ? [code, '0x' + code.slice(-8)] : [];
            const match = label.includes(query) || codes.some((c) => c.includes(query));
            usage_button.classList.toggle('d-none', !match);
            usage_button.removeAttribute('data-preferred-result');
            if (match) {
                hits++;
                last_match = usage_button;
            }
            if ((label == query) || codes.includes(query)) {
                exact_match = usage_button;
            }
        });
        let have_preferred_result = false;
        if (exact_match) {
            exact_match.setAttribute('data-preferred-result', "1");
            have_preferred_result = true;
        } else {
            if (hits == 1) {
                last_match.setAttribute('data-preferred-result', "1");
                have_preferred_result = true;
            }
        }
        element.closest('div').querySelector('.have_preferred_result_checkmark').classList.toggle('d-none', !have_preferred_result);
    }
}