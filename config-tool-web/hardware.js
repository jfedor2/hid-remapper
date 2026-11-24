// Hardware settings page: pin overrides (HardwareConfig) for running the
// firmware on a board it wasn't built for.

import * as pbdev from './pb_device.js';

let device = null;
let device_info = null;
let busy = false;

document.addEventListener("DOMContentLoaded", function () {
    pbdev.pb_types.catch((e) => show_error(e.message));
    document.getElementById("open_device").addEventListener("click", open_device);
    document.getElementById("save").addEventListener("click", save);
    document.getElementById("reset").addEventListener("click", reset);
    document.getElementById("reboot").addEventListener("click", reboot);
    document.getElementById("usb_port_count").addEventListener("change", () => set_port_rows({ 'ports': current_port_values() }));

    if ("hid" in navigator) {
        navigator.hid.addEventListener('disconnect', (event) => {
            if (event.device === device) {
                device = null;
                show_settings(false);
            }
        });
    } else {
        show_error("Your browser doesn't support WebHID. Try Chrome (desktop version) or a Chrome-based browser.");
    }
});

function show_error(message) {
    const element = document.getElementById("error");
    element.innerText = message;
    element.classList.toggle("d-none", !message);
}

function show_info(message) {
    const element = document.getElementById("info");
    element.innerText = message;
    element.classList.toggle("d-none", !message);
}

function show_settings(visible) {
    document.getElementById("settings").classList.toggle("d-none", !visible);
}

async function guarded(f) {
    if (busy) {
        return;
    }
    busy = true;
    try {
        await f();
    } catch (e) {
        show_error(e.message ?? e);
    }
    busy = false;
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

function pin_input_value(pin) {
    return pin < 0 ? '' : pin.toString();
}

function parse_pin(element, what) {
    const text = element.value.trim();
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
        const row = document.createElement("tr");
        row.innerHTML = '<td class="ps-4">Port ' + (i + 1) + ' D+ pin<br><small class="text-muted" id="port_dm_' + i + '"></small></td>' +
            '<td><input type="number" min="0" class="form-control pin-input" id="port_dp_' + i + '"></td>' +
            '<td class="text-muted">' + (i < defaults.ports.length ? pin_text(defaults.ports[i]) : '') + '</td>';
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
    document.getElementById("usb_port_count_default").innerText = defaults.ports.length.toString();
    set_port_rows(pins);

    document.getElementById("vbus_enable_pin").value = pin_input_value(pins.vbus_enable_pin);
    document.getElementById("vbus_enable_pin_default").innerText = pin_text(defaults.vbus_enable_pin);
    document.getElementById("vbus_enable_active_high").checked = pins.vbus_enable_active_high;
    document.getElementById("vbus_enable_active_high_default").innerText = defaults.vbus_enable_active_high ? 'yes' : 'no';
    document.getElementById("activity_led_pin").value = pin_input_value(pins.activity_led_pin);
    document.getElementById("activity_led_pin_default").innerText = pin_text(defaults.activity_led_pin);
    document.getElementById("activity_led_inverted").checked = pins.activity_led_inverted;
    document.getElementById("activity_led_inverted_default").innerText = defaults.activity_led_inverted ? 'yes' : 'no';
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

async function load_from_device() {
    const pb = await pbdev.pb_types;
    device_info = await pbdev.read_device_info(device);
    const stored = pb.HardwareConfig.decode(await pbdev.read_blob(device, pbdev.BLOB_HARDWARE_CONFIG));
    const defaults = pins_from_message(device_info.hardware_defaults);
    const effective = pins_from_message(device_info.hardware_effective);

    let notes = [];
    let desired = apply_overrides(defaults, stored);
    if ((stored.board != '') && (stored.board != device_info.board)) {
        notes.push('The stored settings were made for a different build (' + stored.board + ') and are ignored.');
        desired = defaults;
    }

    fill_form(desired);
    document.getElementById("device_description").innerText =
        device.productName + ', ' + device_info.board + ' build, ' +
        pb.Variant.valuesById[device_info.variant].replace('VARIANT_', '').toLowerCase() + ' variant.';
    notes.push(same_pins(desired, effective)
        ? 'The device is using these settings.'
        : 'The saved settings are different from the ones the device is using. Restart the device to apply them.');
    document.getElementById("status").innerText = notes.join(' ');
}

async function open_device() {
    await guarded(async () => {
        show_error('');
        show_info('');
        show_settings(false);

        const devices = await navigator.hid.requestDevice({
            filters: [{ usagePage: 0xFF00, usage: 0x0020 }]
        });
        const config_interface = devices?.find(d => d.collections.some(c => c.usagePage == 0xff00));
        if (config_interface === undefined) {
            return;
        }
        device = config_interface;
        if (!device.opened) {
            await device.open();
        }

        if (await pbdev.probe(device) === null) {
            device = null;
            show_error('This firmware is too old for hardware settings. You can upgrade it with the main configuration tool.');
            return;
        }
        const pb = await pbdev.pb_types;
        const info = await pbdev.read_device_info(device);
        if (info.compat_version != pbdev.SUPPORTED_COMPAT_VERSION) {
            device = null;
            show_error('You might have a newer version of the firmware on your HID Remapper than this configuration tool was made for.');
            return;
        }
        if (!info.features.includes(pb.Feature.values.FEATURE_HARDWARE_CONFIG)) {
            device = null;
            show_info('This version of the firmware doesn\'t have hardware settings. For now only the single-board (non-dual, non-Bluetooth) version has them.');
            return;
        }

        await load_from_device();
        show_settings(true);
    });
}

async function write_and_reload(message) {
    const pb = await pbdev.pb_types;
    const bytes = pb.HardwareConfig.encode(pb.HardwareConfig.create(message)).finish();
    try {
        await pbdev.write_blob(device, pbdev.BLOB_HARDWARE_CONFIG, bytes, true);
    } catch (e) {
        if (e instanceof pbdev.StatusError && e.status == pbdev.STATUS_INVALID) {
            throw new Error('The device rejected these settings. Check that the pins are in range and that no pin is used twice: each USB port uses its D+ pin and the next one for D-, and the firmware may need some pins for other things, like its debug output.');
        }
        throw e;
    }
    await load_from_device();
}

async function save() {
    if (device == null) {
        return;
    }
    await guarded(async () => {
        show_error('');
        await write_and_reload(overrides_message(read_form()));
    });
}

async function reset() {
    if (device == null) {
        return;
    }
    await guarded(async () => {
        show_error('');
        await write_and_reload({});
    });
}

async function reboot() {
    if (device == null) {
        return;
    }
    await guarded(async () => {
        show_error('');
        await pbdev.pb_command(device, pbdev.REBOOT);
        device = null;
        show_settings(false);
        show_info('The device is restarting. Open it again to check the settings it\'s using.');
    });
}
