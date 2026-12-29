// Hardware tab: pin overrides (HardwareConfig) for running the firmware on a
// board it wasn't built for.

import * as pbdev from './pb_device.js';

// From the device the settings were read from, null if there are none to show.
let device_info = null;
// The pins that were in the form after reading them from or writing them to the device.
let saved_pins = null;

export function setup_hardware() {
    document.getElementById("hardware_show").addEventListener("click", () => {
        document.getElementById("hardware_show").classList.add("d-none");
        document.getElementById("hardware_container").classList.remove("d-none");
    });
    document.getElementById("usb_port_count").addEventListener("change", () => set_port_rows({ 'ports': current_port_values() }));
}

function show_message(message) {
    document.getElementById("hardware_message").innerText = message;
    document.getElementById("hardware_message").classList.toggle("d-none", !message);
    document.getElementById("hardware_settings").classList.toggle("d-none", !!message);
}

export function clear_hardware() {
    device_info = null;
    saved_pins = null;
    show_message('Connect to HID Remapper and click "Load from device".');
}

// Pins as plain values: { ports: [dp pins], vbus_enable_pin, vbus_enable_active_high, activity_led_pin, activity_led_inverted }
function pins_from_message(m) {
    return {
        'ports': Array.from(m.usb_host_ports?.dp_pins ?? []),
        'vbus_enable_pin': m.vbus_enable_pin,
        'vbus_enable_active_high': m.vbus_enable_active_high,
        'activity_led_pin': m.activity_led_pin,
        'activity_led_inverted': m.activity_led_inverted,
    };
}

function has(message, field) {
    return Object.prototype.hasOwnProperty.call(message, field);
}

// The build defaults with the stored overrides applied.
function apply_overrides(defaults, stored) {
    let pins = structuredClone(defaults);
    if (has(stored, 'usb_host_ports')) {
        pins.ports = Array.from(stored.usb_host_ports.dp_pins);
    }
    for (const field of ['vbus_enable_pin', 'vbus_enable_active_high', 'activity_led_pin', 'activity_led_inverted']) {
        if (has(stored, field)) {
            pins[field] = stored[field];
        }
    }
    return pins;
}

function same_pins(a, b) {
    return JSON.stringify(a) == JSON.stringify(b);
}

function pin_text(pin) {
    return pin < 0 ? 'none' : 'GPIO' + pin;
}

function build_default_text(value) {
    return 'Build default: ' + value;
}

function pin_input_value(pin) {
    return pin < 0 ? '' : pin.toString();
}

function parse_pin(element, what) {
    const text = element.value.trim();
    if (element.validity.badInput) {
        throw new Error(what + ' is not a pin number.');
    }
    if (text == '') {
        return -1;
    }
    const pin = Number(text);
    if (!Number.isInteger(pin) || pin < 0) {
        throw new Error(what + ': "' + text + '" is not a pin number.');
    }
    return pin;
}

// What's in the port inputs now, without validating it.
function current_port_values() {
    let values = [];
    for (let i = 0; document.getElementById("port_dp_" + i) !== null; i++) {
        const text = document.getElementById("port_dp_" + i).value.trim();
        values.push(text == '' ? -1 : Number(text));
    }
    return values;
}

function set_port_rows(pins) {
    const count = Number(document.getElementById("usb_port_count").value);
    const defaults = pins_from_message(device_info.hardware_defaults);
    const rows = document.getElementById("usb_port_rows");
    rows.replaceChildren();
    for (let i = 0; i < count; i++) {
        const row = document.createElement("div");
        row.className = "row mt-3";
        row.innerHTML = '<div class="col-4 text-end"><label for="port_dp_' + i + '" class="col-form-label">Port ' + (i + 1) + ' D+ pin</label></div>' +
            '<div class="col-3"><input type="number" min="0" class="form-control text-end" id="port_dp_' + i + '">' +
            '<div class="form-text text-end" id="port_dm_' + i + '"></div></div>' +
            '<div class="col-5 col-form-label text-muted">' + (i < defaults.ports.length ? build_default_text(pin_text(defaults.ports[i])) : '') + '</div>';
        rows.appendChild(row);
        const input = document.getElementById("port_dp_" + i);
        input.value = i < pins.ports.length ? pin_input_value(pins.ports[i]) : '';
        const update_dm = () => {
            const dp = Number(input.value);
            document.getElementById("port_dm_" + i).innerText =
                (input.value.trim() != '' && Number.isInteger(dp)) ? 'D- is GPIO' + (dp + 1) : '';
        };
        input.addEventListener("input", update_dm);
        update_dm();
    }
}

function fill_form(pins) {
    const defaults = pins_from_message(device_info.hardware_defaults);

    const select = document.getElementById("usb_port_count");
    select.replaceChildren();
    for (let n = 1; n <= device_info.max_usb_host_ports; n++) {
        select.add(new Option(n.toString(), n.toString()));
    }
    select.value = pins.ports.length.toString();
    document.getElementById("usb_port_count_default").innerText = build_default_text(defaults.ports.length.toString());
    set_port_rows(pins);

    document.getElementById("vbus_enable_pin").value = pin_input_value(pins.vbus_enable_pin);
    document.getElementById("vbus_enable_pin_default").innerText = build_default_text(pin_text(defaults.vbus_enable_pin));
    document.getElementById("vbus_enable_active_high").checked = pins.vbus_enable_active_high;
    document.getElementById("vbus_enable_active_high_default").innerText = build_default_text(defaults.vbus_enable_active_high ? 'yes' : 'no');
    document.getElementById("activity_led_pin").value = pin_input_value(pins.activity_led_pin);
    document.getElementById("activity_led_pin_default").innerText = build_default_text(pin_text(defaults.activity_led_pin));
    document.getElementById("activity_led_inverted").checked = pins.activity_led_inverted;
    document.getElementById("activity_led_inverted_default").innerText = build_default_text(defaults.activity_led_inverted ? 'yes' : 'no');
}

function read_form() {
    const count = Number(document.getElementById("usb_port_count").value);
    let ports = [];
    for (let i = 0; i < count; i++) {
        const input = document.getElementById("port_dp_" + i);
        const pin = input ? parse_pin(input, 'Port ' + (i + 1) + ' D+ pin') : -1;
        if (pin < 0) {
            throw new Error('Port ' + (i + 1) + ' needs a D+ pin.');
        }
        ports.push(pin);
    }
    return {
        'ports': ports,
        'vbus_enable_pin': parse_pin(document.getElementById("vbus_enable_pin"), 'VBUS enable pin'),
        'vbus_enable_active_high': document.getElementById("vbus_enable_active_high").checked,
        'activity_led_pin': parse_pin(document.getElementById("activity_led_pin"), 'Activity LED pin'),
        'activity_led_inverted': document.getElementById("activity_led_inverted").checked,
    };
}

// Only what differs from the build defaults is stored, so the rest keeps
// following the build.
function overrides_message(pins) {
    const defaults = pins_from_message(device_info.hardware_defaults);
    let m = {};
    if (JSON.stringify(pins.ports) != JSON.stringify(defaults.ports)) {
        m.usb_host_ports = { 'dp_pins': pins.ports };
    }
    for (const field of ['vbus_enable_pin', 'vbus_enable_active_high', 'activity_led_pin', 'activity_led_inverted']) {
        if (pins[field] != defaults[field]) {
            m[field] = pins[field];
        }
    }
    if (Object.keys(m).length > 0) {
        m.board = device_info.board;
    }
    return m;
}

// What show_hardware() needs, or null if the firmware doesn't have hardware settings.
export async function read_hardware(device, info) {
    const pb = await pbdev.pb_types;
    if (!info.features.includes(pb.Feature.values.FEATURE_HARDWARE_CONFIG)) {
        return null;
    }
    return {
        'info': info,
        'stored': pb.HardwareConfig.decode(await pbdev.read_blob(device, pbdev.BLOB_HARDWARE_CONFIG)),
        'description': device.productName + ', ' + info.board + ' build, ' +
            pb.Variant.valuesById[info.variant].replace('VARIANT_', '').toLowerCase() + ' variant.',
    };
}

export function show_hardware(hardware) {
    clear_hardware();
    if (hardware === null) {
        show_message('This version of the firmware doesn\'t have hardware settings. For now only the single-board (non-dual, non-Bluetooth) version has them.');
        return;
    }

    const stored = hardware.stored;
    device_info = hardware.info;
    const defaults = pins_from_message(device_info.hardware_defaults);
    // The device ignores settings made for a different build.
    const ignored = (stored.board != '') && (stored.board != device_info.board);
    fill_form(ignored ? defaults : apply_overrides(defaults, stored));
    saved_pins = read_form();
    document.getElementById("hardware_device_description").innerText = hardware.description;
    show_message('');
}

// The pins in the form if they've been changed, null otherwise.
export function changed_hardware() {
    if (saved_pins === null) {
        return null;
    }
    const pins = read_form();
    return same_pins(pins, saved_pins) ? null : pins;
}

export async function write_hardware(device, pins) {
    const pb = await pbdev.pb_types;
    const bytes = pb.HardwareConfig.encode(pb.HardwareConfig.create(overrides_message(pins))).finish();
    try {
        await pbdev.write_blob(device, pbdev.BLOB_HARDWARE_CONFIG, bytes, true);
    } catch (e) {
        if (e instanceof pbdev.StatusError && e.status == pbdev.STATUS_INVALID) {
            throw new Error('The device rejected the hardware settings. Check that the pins are in range and that no pin is used twice: each USB port uses its D+ pin and the next one for D-, and the firmware may need some pins for other things, like its debug output.');
        }
        throw e;
    }
    if (saved_pins !== null) {
        saved_pins = pins;
    }
}
