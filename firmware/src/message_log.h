#ifndef _MESSAGE_LOG_H_
#define _MESSAGE_LOG_H_

#include <stdint.h>

#include "remapper.h"

// Sent to the config tool, so don't change the numbers.
enum class LogType : uint8_t {
    GENERAL = 0,
};

// Queues a message (text in UTF-8, cut off if it's too long) for the log that the config
// tool shows. If nobody's listening, it's lost. Not for interrupt handlers.
void log_message(LogType type, const char* format, ...) __attribute__((format(printf, 2, 3)));

// Sends the oldest message that hasn't been sent, if there is one. Returns true if it did.
bool send_log_report(send_report_t do_send_report);

#endif
