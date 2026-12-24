#ifndef SH01_REMOTE_LINK_H
#define SH01_REMOTE_LINK_H
#include <stdint.h>
void remote_init(uint32_t now);
/* Call after sensor_task(); does nothing while a sensor owns the bus. */
void remote_task(uint32_t now);
#endif
