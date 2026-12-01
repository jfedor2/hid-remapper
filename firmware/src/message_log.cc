#include "message_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "our_descriptor.h"
#include "platform.h"
#include "types.h"

// Messages waiting to be sent, oldest first. Each is a type byte, a length byte and
// the text.
#define LOG_QUEUE_SIZE 256

static uint8_t log_queue[LOG_QUEUE_SIZE];
static uint16_t log_start = 0;
static uint16_t log_used = 0;

static uint8_t log_get(uint16_t offset) {
    return log_queue[(log_start + offset) % LOG_QUEUE_SIZE];
}

static void log_put(uint8_t byte) {
    log_queue[(log_start + log_used++) % LOG_QUEUE_SIZE] = byte;
}

static void log_drop_message() {
    uint16_t size = 2 + log_get(1);
    log_start = (log_start + size) % LOG_QUEUE_SIZE;
    log_used -= size;
}

void log_message(LogType type, const char* format, ...) {
    char text[LOG_TEXT_SIZE + 1];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    uint8_t length = strlen(text);

    my_mutex_enter(MutexId::LOG);
    while (log_used + 2 + length > LOG_QUEUE_SIZE) {
        log_drop_message();
    }
    log_put((uint8_t) type);
    log_put(length);
    for (int i = 0; i < length; i++) {
        log_put(text[i]);
    }
    my_mutex_exit(MutexId::LOG);
}

bool send_log_report(send_report_t do_send_report) {
    bool sent = false;

    my_mutex_enter(MutexId::LOG);
    if (log_used > 0) {
        log_report_t report = { .report_id = REPORT_ID_LOG, .type = log_get(0) };
        uint8_t length = log_get(1);
        for (int i = 0; i < length; i++) {
            report.text[i] = log_get(2 + i);
        }
        sent = do_send_report(1, (const uint8_t*) &report, sizeof(report));
        if (sent) {
            log_drop_message();
        }
    }
    my_mutex_exit(MutexId::LOG);

    return sent;
}
