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

Purpose of the ISR Button (Why We Use This Button)
The ISR button is designed as a manual emergency/shutdown and alert button. Some realistic use cases:
Emergency Condition
If the user notices something abnormal (e.g., strange smell, smoke, sensor giving wrong readings, or the room feels uncomfortable), they can press the button.
The system immediately goes into shutdown mode, turns OFF all normal indicators, and turns ON the red LED and buzzer to signal a problem.

Maintenance Mode
Technicians can press the button before working on the system to force it into a safe state, ensuring the AC/heater (simulated by LEDs) will not turn on automatically while they are servicing it.

User Alert / Attention
The buzzer beeping 5 times and the red LED provide audio and visual alerts, making it clear that the system is no longer operating normally and needs attention.
In real-world HVAC systems, such a button can represent a panic switch, manual override, or fault indication trigger for safety and regulatory requirements.
