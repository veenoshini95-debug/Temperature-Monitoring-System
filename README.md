# Temperature-Monitoring-System
Smart Temperature Monitoring System using ESP32-C3 XIAO Seeed Studios
The firmware is developed using ESP-IDF and FreeRTOS, with three main tasks and shared objects:
Sensor task (sensor_task)
Periodically reads temperature and humidity from the DHT11 sensor every 2 seconds.
Sends the measured temperature to a FreeRTOS queue (sensor_queue).

Control task (control_task)
Receives the temperature value from the queue.
Implements the temperature control logic using two thresholds:
HIGH_THRESHOLD_C = 32°C (too hot)
LOW_THRESHOLD_C = 28°C (too cold)
Control behaviour:
If Temp ≥ 32°C → Blue LED ON (AC ON), others OFF.
If Temp ≤ 28°C → Yellow LED ON (Heater ON), others OFF.
If 28°C < Temp < 32°C → White LED ON (Comfort zone), others OFF.
If the system is in shutdown state (Red LED ON), this task skips automatic control to respect the manual override.
Safety task (safety_task)
Uses an event group and listens for SHUTDOWN_EVENT_BIT.
When the shutdown bit is set by the button ISR, it:
Turns OFF Blue, Yellow, and White LEDs.
Turns ON the Red LED (shutdown/alarm indication).
Activates the buzzer and beeps 5 times.
This task represents a safety and alert mechanism in the system.

Button ISR (button_isr_handler)
Triggered on falling edge when the button is pressed.
Sets the SHUTDOWN_EVENT_BIT in the event group from ISR context.
This ensures a fast response to user input without blocking the main tasks.
