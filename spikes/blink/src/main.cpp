// Step 0: blink the on-board LED and print to the serial port.
// If the text reads well at 115200, the board's crystal and clock are fine.
#include <Arduino.h>

const int LED = 2;  // the blue LED on most ESP32 DevKit boards

void setup() {
  Serial.begin(115200);
  pinMode(LED, OUTPUT);
  delay(500);
  Serial.println();
  Serial.printf("Bedaya blink: %s rev %d, %d cores, %d MHz, flash %u MB\n",
                ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(),
                ESP.getCpuFreqMHz(), ESP.getFlashChipSize() / (1024 * 1024));
  Serial.printf("XTAL: %u MHz, free heap: %u bytes\n", getXtalFrequencyMhz(),
                ESP.getFreeHeap());
}

void loop() {
  static int n = 0;
  digitalWrite(LED, HIGH);
  delay(500);
  digitalWrite(LED, LOW);
  delay(500);
  Serial.printf("tick %d\n", ++n);
}
