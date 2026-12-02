// esp_can: MicroPython binding for the ESP32 built-in CAN controller (TWAI).
//
// Usage:
//   from esp_can import CAN
//   can = CAN(0, tx=17, rx=18, baudrate=500000, mode=CAN.NORMAL)
//   can.send(0x7DF, b'\x02\x01\x0c\x55\x55\x55\x55\x55')
//   msg = can.recv(100)          # (id, data, rtr, ext) or None
//
// Needs an external 3.3 V CAN transceiver (e.g. SN65HVD230) between the
// TX/RX pins and the CAN-H / CAN-L wires.

#include <string.h>

#include "py/runtime.h"
#include "py/obj.h"
#include "py/mperrno.h"
#include "py/mphal.h"

#include "driver/twai.h"
#include "freertos/FreeRTOS.h"

#define MODE_NORMAL      (0)
#define MODE_NO_ACK      (1)
#define MODE_LISTEN_ONLY (2)

#define STATE_STOPPED    (0)
#define STATE_RUNNING    (1)
#define STATE_BUS_OFF    (2)
#define STATE_RECOVERING (3)

typedef struct _esp_can_obj_t {
    mp_obj_base_t base;
    bool installed;
    uint8_t mode;
    int tx;
    int rx;
    uint32_t baudrate;
} esp_can_obj_t;

const mp_obj_type_t esp_can_type;

// Only one TWAI controller is supported by the legacy driver.
static esp_can_obj_t esp_can_singleton = {{&esp_can_type}, false, 0, -1, -1, 0};

static void raise_esp_err(esp_err_t err) {
    if (err == ESP_ERR_TIMEOUT) {
        mp_raise_OSError(MP_ETIMEDOUT);
    }
    mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("CAN error %d (%s)"),
        (int)err, esp_err_to_name(err));
}

static void check(esp_err_t err) {
    if (err != ESP_OK) {
        raise_esp_err(err);
    }
}

static void driver_teardown(void) {
    twai_status_info_t info;
    // twai_get_status_info() fails with INVALID_STATE if no driver is installed.
    // This also catches a driver left installed by a previous run (soft reset).
    if (twai_get_status_info(&info) == ESP_OK) {
        if (info.state != TWAI_STATE_STOPPED) {
            twai_stop();
        }
        twai_driver_uninstall();
    }
    esp_can_singleton.installed = false;
}

static bool timing_for(uint32_t baud, twai_timing_config_t *t) {
    switch (baud) {
        case 25000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_25KBITS(); *t = c; return true; }
        case 50000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_50KBITS(); *t = c; return true; }
        case 100000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_100KBITS(); *t = c; return true; }
        case 125000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_125KBITS(); *t = c; return true; }
        case 250000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_250KBITS(); *t = c; return true; }
        case 500000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_500KBITS(); *t = c; return true; }
        case 800000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_800KBITS(); *t = c; return true; }
        case 1000000: { twai_timing_config_t c = TWAI_TIMING_CONFIG_1MBITS(); *t = c; return true; }
        default: return false;
    }
}

// CAN(bus=0, *, tx, rx, baudrate=500000, mode=CAN.NORMAL, filter=None, rx_queue=32)
//   filter: None (accept everything) or (id, mask) for standard 11-bit IDs.
//           mask bits set to 1 must match. Example for OBD-II replies
//           0x7E8..0x7EF: filter=(0x7E8, 0x7F8)
static mp_obj_t esp_can_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *all_args) {
    enum { ARG_bus, ARG_tx, ARG_rx, ARG_baudrate, ARG_mode, ARG_filter, ARG_rx_queue };
    static const mp_arg_t allowed_args[] = {
        { MP_QSTR_bus,      MP_ARG_INT, {.u_int = 0} },
        { MP_QSTR_tx,       MP_ARG_KW_ONLY | MP_ARG_REQUIRED | MP_ARG_INT, {.u_int = -1} },
        { MP_QSTR_rx,       MP_ARG_KW_ONLY | MP_ARG_REQUIRED | MP_ARG_INT, {.u_int = -1} },
        { MP_QSTR_baudrate, MP_ARG_KW_ONLY | MP_ARG_INT, {.u_int = 500000} },
        { MP_QSTR_mode,     MP_ARG_KW_ONLY | MP_ARG_INT, {.u_int = MODE_NORMAL} },
        { MP_QSTR_filter,   MP_ARG_KW_ONLY | MP_ARG_OBJ, {.u_obj = mp_const_none} },
        { MP_QSTR_rx_queue, MP_ARG_KW_ONLY | MP_ARG_INT, {.u_int = 32} },
    };
    mp_arg_val_t args[MP_ARRAY_SIZE(allowed_args)];
    mp_arg_parse_all_kw_array(n_args, n_kw, all_args, MP_ARRAY_SIZE(allowed_args), allowed_args, args);

    if (args[ARG_bus].u_int != 0) {
        mp_raise_ValueError(MP_ERROR_TEXT("only bus 0 is supported"));
    }

    twai_mode_t idf_mode;
    switch (args[ARG_mode].u_int) {
        case MODE_NORMAL: idf_mode = TWAI_MODE_NORMAL; break;
        case MODE_NO_ACK: idf_mode = TWAI_MODE_NO_ACK; break;
        case MODE_LISTEN_ONLY: idf_mode = TWAI_MODE_LISTEN_ONLY; break;
        default: mp_raise_ValueError(MP_ERROR_TEXT("invalid mode"));
    }

    twai_timing_config_t t_config;
    if (!timing_for(args[ARG_baudrate].u_int, &t_config)) {
        mp_raise_ValueError(MP_ERROR_TEXT("baudrate must be 25k/50k/100k/125k/250k/500k/800k/1M"));
    }

    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    if (args[ARG_filter].u_obj != mp_const_none) {
        mp_obj_t *items;
        mp_obj_get_array_fixed_n(args[ARG_filter].u_obj, 2, &items);
        uint32_t id = mp_obj_get_int(items[0]) & 0x7FF;
        uint32_t mask = mp_obj_get_int(items[1]) & 0x7FF;
        // Single filter, standard frame: ID lives in bits 31..21.
        // In the TWAI acceptance mask a 1 means "don't care".
        f_config.acceptance_code = id << 21;
        f_config.acceptance_mask = ~(mask << 21);
        f_config.single_filter = true;
    }

    // Clean up any driver left over from a previous run (e.g. after soft reset).
    driver_teardown();

    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(
        (gpio_num_t)args[ARG_tx].u_int, (gpio_num_t)args[ARG_rx].u_int, idf_mode);
    int q = args[ARG_rx_queue].u_int;
    g_config.rx_queue_len = (q < 1) ? 1 : (q > 256 ? 256 : q);
    g_config.tx_queue_len = 8;

    check(twai_driver_install(&g_config, &t_config, &f_config));
    esp_err_t err = twai_start();
    if (err != ESP_OK) {
        twai_driver_uninstall();
        raise_esp_err(err);
    }

    esp_can_obj_t *self = &esp_can_singleton;
    self->installed = true;
    self->mode = args[ARG_mode].u_int;
    self->tx = args[ARG_tx].u_int;
    self->rx = args[ARG_rx].u_int;
    self->baudrate = args[ARG_baudrate].u_int;
    return MP_OBJ_FROM_PTR(self);
}

static void ensure_installed(esp_can_obj_t *self) {
    if (!self->installed) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("CAN not initialised (call CAN(...) again)"));
    }
}

static void esp_can_print(const mp_print_t *print, mp_obj_t self_in, mp_print_kind_t kind) {
    esp_can_obj_t *self = MP_OBJ_TO_PTR(self_in);
    static const char *modes[] = {"NORMAL", "NO_ACK", "LISTEN_ONLY"};
    if (!self->installed) {
        mp_printf(print, "CAN(deinitialised)");
        return;
    }
    mp_printf(print, "CAN(0, tx=%d, rx=%d, baudrate=%u, mode=%s)",
        self->tx, self->rx, (unsigned)self->baudrate, modes[self->mode]);
}

// send(id, data, *, extended=False, timeout=100)
static mp_obj_t esp_can_send(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    enum { ARG_id, ARG_data, ARG_extended, ARG_timeout };
    static const mp_arg_t allowed_args[] = {
        { MP_QSTR_id,       MP_ARG_REQUIRED | MP_ARG_INT, {.u_int = 0} },
        { MP_QSTR_data,     MP_ARG_REQUIRED | MP_ARG_OBJ, {.u_obj = mp_const_none} },
        { MP_QSTR_extended, MP_ARG_KW_ONLY | MP_ARG_BOOL, {.u_bool = false} },
        { MP_QSTR_timeout,  MP_ARG_KW_ONLY | MP_ARG_INT, {.u_int = 100} },
    };
    esp_can_obj_t *self = MP_OBJ_TO_PTR(pos_args[0]);
    mp_arg_val_t args[MP_ARRAY_SIZE(allowed_args)];
    mp_arg_parse_all(n_args - 1, pos_args + 1, kw_args, MP_ARRAY_SIZE(allowed_args), allowed_args, args);
    ensure_installed(self);

    if (self->mode == MODE_LISTEN_ONLY) {
        mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("cannot send in LISTEN_ONLY mode"));
    }

    mp_buffer_info_t buf;
    mp_get_buffer_raise(args[ARG_data].u_obj, &buf, MP_BUFFER_READ);
    if (buf.len > 8) {
        mp_raise_ValueError(MP_ERROR_TEXT("data must be 0..8 bytes"));
    }

    twai_message_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.identifier = args[ARG_id].u_int & (args[ARG_extended].u_bool ? 0x1FFFFFFF : 0x7FF);
    msg.extd = args[ARG_extended].u_bool ? 1 : 0;
    msg.data_length_code = buf.len;
    memcpy(msg.data, buf.buf, buf.len);
    if (self->mode == MODE_NO_ACK) {
        msg.self = 1;  // self-reception request, used for loopback testing
    }

    esp_err_t err;
    TickType_t ticks = pdMS_TO_TICKS(args[ARG_timeout].u_int < 0 ? 0 : args[ARG_timeout].u_int);
    MP_THREAD_GIL_EXIT();
    err = twai_transmit(&msg, ticks);
    MP_THREAD_GIL_ENTER();
    check(err);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(esp_can_send_obj, 1, esp_can_send);

// recv(timeout=0) -> (id, data, rtr, ext) or None if nothing arrived in time
static mp_obj_t esp_can_recv(size_t n_args, const mp_obj_t *args) {
    esp_can_obj_t *self = MP_OBJ_TO_PTR(args[0]);
    ensure_installed(self);
    mp_int_t timeout = (n_args > 1) ? mp_obj_get_int(args[1]) : 0;
    TickType_t ticks = pdMS_TO_TICKS(timeout < 0 ? 0 : timeout);

    twai_message_t msg;
    esp_err_t err;
    MP_THREAD_GIL_EXIT();
    err = twai_receive(&msg, ticks);
    MP_THREAD_GIL_ENTER();

    if (err == ESP_ERR_TIMEOUT) {
        return mp_const_none;
    }
    check(err);

    uint8_t len = msg.data_length_code > 8 ? 8 : msg.data_length_code;
    mp_obj_t tuple[4] = {
        mp_obj_new_int_from_uint(msg.identifier),
        mp_obj_new_bytes(msg.data, msg.rtr ? 0 : len),
        mp_obj_new_bool(msg.rtr),
        mp_obj_new_bool(msg.extd),
    };
    return mp_obj_new_tuple(4, tuple);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(esp_can_recv_obj, 1, 2, esp_can_recv);

// any() -> number of messages waiting
static mp_obj_t esp_can_any(mp_obj_t self_in) {
    esp_can_obj_t *self = MP_OBJ_TO_PTR(self_in);
    ensure_installed(self);
    twai_status_info_t info;
    check(twai_get_status_info(&info));
    return mp_obj_new_int(info.msgs_to_rx);
}
static MP_DEFINE_CONST_FUN_OBJ_1(esp_can_any_obj, esp_can_any);

// state() -> CAN.STOPPED / RUNNING / BUS_OFF / RECOVERING
static mp_obj_t esp_can_state(mp_obj_t self_in) {
    esp_can_obj_t *self = MP_OBJ_TO_PTR(self_in);
    if (!self->installed) {
        return MP_OBJ_NEW_SMALL_INT(STATE_STOPPED);
    }
    twai_status_info_t info;
    check(twai_get_status_info(&info));
    int s;
    switch (info.state) {
        case TWAI_STATE_RUNNING: s = STATE_RUNNING; break;
        case TWAI_STATE_BUS_OFF: s = STATE_BUS_OFF; break;
        case TWAI_STATE_RECOVERING: s = STATE_RECOVERING; break;
        default: s = STATE_STOPPED; break;
    }
    return MP_OBJ_NEW_SMALL_INT(s);
}
static MP_DEFINE_CONST_FUN_OBJ_1(esp_can_state_obj, esp_can_state);

// info() -> dict with error counters and queue levels
static mp_obj_t esp_can_info(mp_obj_t self_in) {
    esp_can_obj_t *self = MP_OBJ_TO_PTR(self_in);
    ensure_installed(self);
    twai_status_info_t info;
    check(twai_get_status_info(&info));
    mp_obj_t d = mp_obj_new_dict(7);
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_tx_errors), mp_obj_new_int(info.tx_error_counter));
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_rx_errors), mp_obj_new_int(info.rx_error_counter));
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_tx_pending), mp_obj_new_int(info.msgs_to_tx));
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_rx_pending), mp_obj_new_int(info.msgs_to_rx));
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_tx_failed), mp_obj_new_int(info.tx_failed_count));
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_rx_missed), mp_obj_new_int(info.rx_missed_count));
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_bus_errors), mp_obj_new_int(info.bus_error_count));
    return d;
}
static MP_DEFINE_CONST_FUN_OBJ_1(esp_can_info_obj, esp_can_info);

// restart(): recover from BUS_OFF and start again
static mp_obj_t esp_can_restart(mp_obj_t self_in) {
    esp_can_obj_t *self = MP_OBJ_TO_PTR(self_in);
    ensure_installed(self);
    twai_status_info_t info;
    check(twai_get_status_info(&info));
    if (info.state == TWAI_STATE_BUS_OFF) {
        check(twai_initiate_recovery());
        // Recovery needs 128 x 11 recessive bits; wait up to ~200 ms.
        for (int i = 0; i < 20; i++) {
            mp_hal_delay_ms(10);
            check(twai_get_status_info(&info));
            if (info.state == TWAI_STATE_STOPPED) {
                break;
            }
        }
    }
    if (info.state == TWAI_STATE_STOPPED) {
        check(twai_start());
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(esp_can_restart_obj, esp_can_restart);

// deinit(): release the controller and pins
static mp_obj_t esp_can_deinit(mp_obj_t self_in) {
    (void)self_in;
    driver_teardown();
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(esp_can_deinit_obj, esp_can_deinit);

static const mp_rom_map_elem_t esp_can_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR_send), MP_ROM_PTR(&esp_can_send_obj) },
    { MP_ROM_QSTR(MP_QSTR_recv), MP_ROM_PTR(&esp_can_recv_obj) },
    { MP_ROM_QSTR(MP_QSTR_any), MP_ROM_PTR(&esp_can_any_obj) },
    { MP_ROM_QSTR(MP_QSTR_state), MP_ROM_PTR(&esp_can_state_obj) },
    { MP_ROM_QSTR(MP_QSTR_info), MP_ROM_PTR(&esp_can_info_obj) },
    { MP_ROM_QSTR(MP_QSTR_restart), MP_ROM_PTR(&esp_can_restart_obj) },
    { MP_ROM_QSTR(MP_QSTR_deinit), MP_ROM_PTR(&esp_can_deinit_obj) },

    { MP_ROM_QSTR(MP_QSTR_NORMAL), MP_ROM_INT(MODE_NORMAL) },
    { MP_ROM_QSTR(MP_QSTR_NO_ACK), MP_ROM_INT(MODE_NO_ACK) },
    { MP_ROM_QSTR(MP_QSTR_LISTEN_ONLY), MP_ROM_INT(MODE_LISTEN_ONLY) },

    { MP_ROM_QSTR(MP_QSTR_STOPPED), MP_ROM_INT(STATE_STOPPED) },
    { MP_ROM_QSTR(MP_QSTR_RUNNING), MP_ROM_INT(STATE_RUNNING) },
    { MP_ROM_QSTR(MP_QSTR_BUS_OFF), MP_ROM_INT(STATE_BUS_OFF) },
    { MP_ROM_QSTR(MP_QSTR_RECOVERING), MP_ROM_INT(STATE_RECOVERING) },
};
static MP_DEFINE_CONST_DICT(esp_can_locals_dict, esp_can_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(
    esp_can_type,
    MP_QSTR_CAN,
    MP_TYPE_FLAG_NONE,
    make_new, esp_can_make_new,
    print, esp_can_print,
    locals_dict, &esp_can_locals_dict
    );

static const mp_rom_map_elem_t esp_can_module_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_esp_can) },
    { MP_ROM_QSTR(MP_QSTR_CAN), MP_ROM_PTR(&esp_can_type) },
};
static MP_DEFINE_CONST_DICT(esp_can_module_globals, esp_can_module_globals_table);

const mp_obj_module_t esp_can_module = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&esp_can_module_globals,
};

MP_REGISTER_MODULE(MP_QSTR_esp_can, esp_can_module);
