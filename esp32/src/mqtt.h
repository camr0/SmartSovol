// Optional MQTT with Home Assistant discovery.
#pragma once

namespace mqtt {
void begin();  // no-op without a broker in the settings
void loop();
}  // namespace mqtt
