// First-boot image installed by tools/format_sdcard.sh as sdcard/kernel.img.
// Blinks the on-board LED and keeps USB serial/upload servicing responsive.

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(115200);
  delay(1500);
  Serial.println("Pi Zero Arduino core first boot");
  Serial.println("USB upload is ready. Select USB (verified) and upload your sketch.");
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  delay(500);
  digitalWrite(LED_BUILTIN, LOW);
  delay(500);
  Serial.println("First boot is running; USB upload is ready.");
}
