#pragma once
#include <stdbool.h>
typedef struct {
    unsigned active, online_mask;
    bool usb, companion, pairing;
} master_status_t;
// An optional LCD driver can consume this snapshot in a lower-priority task.
master_status_t master_status(void);
