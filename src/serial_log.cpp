#include "serial_log.h"

#include <Arduino.h>
#include <stdarg.h>

void logPrintf(const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if (n >= (int)sizeof(buf)) n = sizeof(buf) - 1;

    // Scrive solo se c'e' spazio per tutto il messaggio: cosi' Serial.write() non deve
    // mai attendere che il PC legga. Se nessuno legge, il messaggio viene perso.
    if (Serial.availableForWrite() < n) return;
    Serial.write((const uint8_t*)buf, (size_t)n);
}
