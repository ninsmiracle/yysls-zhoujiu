/*
  ESP32-S3 MG90S micro servo connectivity test.

  MG90S is a 3-wire hobby servo, not a two-terminal DC motor.

  Wiring for two servos:
    - Servo 1 orange/yellow signal wire -> GPIO 13
    - Servo 2 orange/yellow signal wire -> GPIO 14
    - Servo red power wires             -> 5V external supply or board 5V/VBUS
    - Servo brown/black ground wires    -> GND
    - External supply GND must connect to ESP32 GND

  Do not connect servo power wires to GPIO 13 or GPIO 14.
*/

const int SERVO_1_PIN = 13;
const int SERVO_2_PIN = 14;

const unsigned long BAUD_RATE = 115200;
const unsigned int SERVO_PERIOD_US = 20000;  // 50 Hz
const unsigned int CENTER_US = 1500;

unsigned int wingUpUs = 1150;
unsigned int wingDownUs = 1850;
unsigned int moveMs = 420;
unsigned int returnMs = 520;
unsigned int holdMs = 120;

unsigned int currentServo1Us = CENTER_US;
unsigned int currentServo2Us = CENTER_US;
bool servoSignalsEnabled = true;

unsigned int invertServo2Pulse(unsigned int pulseWidthUs) {
  return (CENTER_US * 2) - pulseWidthUs;
}

void stopServoSignals() {
  digitalWrite(SERVO_1_PIN, LOW);
  digitalWrite(SERVO_2_PIN, LOW);
  pinMode(SERVO_1_PIN, INPUT);
  pinMode(SERVO_2_PIN, INPUT);
  servoSignalsEnabled = false;
}

void emitServoFrame(unsigned int servo1PulseUs, unsigned int servo2PulseUs) {
  pinMode(SERVO_1_PIN, OUTPUT);
  pinMode(SERVO_2_PIN, OUTPUT);
  servo2PulseUs = invertServo2Pulse(servo2PulseUs);

  digitalWrite(SERVO_1_PIN, HIGH);
  digitalWrite(SERVO_2_PIN, HIGH);
  delayMicroseconds(min(servo1PulseUs, servo2PulseUs));

  if (servo1PulseUs < servo2PulseUs) {
    digitalWrite(SERVO_1_PIN, LOW);
    delayMicroseconds(servo2PulseUs - servo1PulseUs);
    digitalWrite(SERVO_2_PIN, LOW);
  } else if (servo2PulseUs < servo1PulseUs) {
    digitalWrite(SERVO_2_PIN, LOW);
    delayMicroseconds(servo1PulseUs - servo2PulseUs);
    digitalWrite(SERVO_1_PIN, LOW);
  } else {
    digitalWrite(SERVO_1_PIN, LOW);
    digitalWrite(SERVO_2_PIN, LOW);
  }

  delayMicroseconds(SERVO_PERIOD_US - max(servo1PulseUs, servo2PulseUs));
}

unsigned int interpolatePulse(unsigned int startUs, unsigned int endUs, float eased) {
  return startUs + (int)(((int)endUs - (int)startUs) * eased);
}

void smoothMoveServos(unsigned int servo1TargetUs, unsigned int servo2TargetUs, unsigned int durationMs) {
  servoSignalsEnabled = true;
  const unsigned int frames = max(1U, durationMs / 20);
  const unsigned int servo1StartUs = currentServo1Us;
  const unsigned int servo2StartUs = currentServo2Us;

  for (unsigned int i = 1; i <= frames; i++) {
    float t = (float)i / (float)frames;
    float eased = t * t * (3.0 - 2.0 * t);

    currentServo1Us = interpolatePulse(servo1StartUs, servo1TargetUs, eased);
    currentServo2Us = interpolatePulse(servo2StartUs, servo2TargetUs, eased);
    emitServoFrame(currentServo1Us, currentServo2Us);
  }

  currentServo1Us = servo1TargetUs;
  currentServo2Us = servo2TargetUs;
}

void holdCurrentPosition(unsigned int durationMs) {
  const unsigned int frames = max(1U, durationMs / 20);

  for (unsigned int i = 0; i < frames; i++) {
    emitServoFrame(currentServo1Us, currentServo2Us);
  }
}

unsigned int scaledPulse(unsigned int pulseWidthUs, int scalePercent) {
  scalePercent = constrain(scalePercent, 0, 150);
  return CENTER_US + (((int)pulseWidthUs - (int)CENTER_US) * scalePercent) / 100;
}

void flapBothServos(int scalePercent) {
  const unsigned int downUs = scaledPulse(wingDownUs, scalePercent);
  const unsigned int upUs = scaledPulse(wingUpUs, scalePercent);

  smoothMoveServos(downUs, downUs, moveMs);
  holdCurrentPosition(holdMs);
  smoothMoveServos(upUs, upUs, returnMs);
  holdCurrentPosition(holdMs);
  smoothMoveServos(CENTER_US, CENTER_US, returnMs);
}

void flapServo1Only(int scalePercent) {
  const unsigned int downUs = scaledPulse(wingDownUs, scalePercent);

  smoothMoveServos(downUs, CENTER_US, moveMs);
  holdCurrentPosition(holdMs);
  smoothMoveServos(CENTER_US, CENTER_US, returnMs);
}

void flapServo2Only(int scalePercent) {
  const unsigned int downUs = scaledPulse(wingDownUs, scalePercent);

  smoothMoveServos(CENTER_US, downUs, moveMs);
  holdCurrentPosition(holdMs);
  smoothMoveServos(CENTER_US, CENTER_US, returnMs);
}

void repeatFlaps(int scalePercent, int count) {
  count = constrain(count, 1, 20);

  for (int i = 0; i < count; i++) {
    flapBothServos(scalePercent);
  }
}

void printHelp() {
  Serial.println();
  Serial.println("ESP32-S3 MG90S servo test ready.");
  Serial.println("Commands:");
  Serial.println("  f - big smooth wing flap");
  Serial.println("  m - small smooth wing flap, 50% amplitude");
  Serial.println("  a - three big smooth flaps");
  Serial.println("  b - three small smooth flaps");
  Serial.println("  1 - test servo on GPIO 13 only");
  Serial.println("  2 - test servo on GPIO 14 only");
  Serial.println("  c - center both servos");
  Serial.println("  s - stop sending servo pulses");
  Serial.println("  flap <scale> <count> - e.g. flap 50 3");
  Serial.println("  cfg <up> <down> <move> <return> <hold> - e.g. cfg 1150 1850 420 520 120");
  Serial.println("  status - print current motion config");
  Serial.println();
}

void printStatus() {
  Serial.print("Config up=");
  Serial.print(wingUpUs);
  Serial.print(" down=");
  Serial.print(wingDownUs);
  Serial.print(" move=");
  Serial.print(moveMs);
  Serial.print(" return=");
  Serial.print(returnMs);
  Serial.print(" hold=");
  Serial.println(holdMs);
}

void handleCommand(String command) {
  command.trim();
  if (command.length() == 0) {
    return;
  }

  int scalePercent = 100;
  int count = 1;
  int nextWingUpUs = 0;
  int nextWingDownUs = 0;
  int nextMoveMs = 0;
  int nextReturnMs = 0;
  int nextHoldMs = 0;

  if (command.equalsIgnoreCase("f")) {
    Serial.println("Big smooth wing flap");
    flapBothServos(100);
  } else if (command.equalsIgnoreCase("m")) {
    Serial.println("Small smooth wing flap");
    flapBothServos(50);
  } else if (command.equalsIgnoreCase("r")) {
    Serial.println("Smooth wing raise");
    smoothMoveServos(scaledPulse(wingUpUs, 100), scaledPulse(wingUpUs, 100), returnMs);
  } else if (command.equalsIgnoreCase("a")) {
    Serial.println("Three big smooth flaps");
    repeatFlaps(100, 3);
  } else if (command.equalsIgnoreCase("b")) {
    Serial.println("Three small smooth flaps");
    repeatFlaps(50, 3);
  } else if (command == "1") {
    Serial.println("GPIO 13 big smooth flap");
    flapServo1Only(100);
  } else if (command == "2") {
    Serial.println("GPIO 14 big smooth flap");
    flapServo2Only(100);
  } else if (command.equalsIgnoreCase("c")) {
    Serial.println("Center both servos");
    smoothMoveServos(CENTER_US, CENTER_US, returnMs);
  } else if (command.equalsIgnoreCase("s")) {
    Serial.println("Stop servo pulses");
    stopServoSignals();
  } else if (command.equalsIgnoreCase("h") || command == "?") {
    printHelp();
  } else if (command.equalsIgnoreCase("status")) {
    printStatus();
  } else if (sscanf(command.c_str(), "flap %d %d", &scalePercent, &count) >= 1) {
    scalePercent = constrain(scalePercent, 0, 150);
    count = constrain(count, 1, 20);
    Serial.print("Custom smooth flaps scale=");
    Serial.print(scalePercent);
    Serial.print(" count=");
    Serial.println(count);
    repeatFlaps(scalePercent, count);
  } else if (sscanf(command.c_str(), "cfg %d %d %d %d %d", &nextWingUpUs, &nextWingDownUs, &nextMoveMs, &nextReturnMs, &nextHoldMs) == 5) {
    wingUpUs = constrain(nextWingUpUs, 500, 2500);
    wingDownUs = constrain(nextWingDownUs, 500, 2500);
    moveMs = constrain(nextMoveMs, 80, 5000);
    returnMs = constrain(nextReturnMs, 80, 5000);
    holdMs = constrain(nextHoldMs, 0, 2000);
    Serial.println("Updated motion config");
    printStatus();
  } else {
    Serial.print("Unknown command: ");
    Serial.println(command);
    printHelp();
  }
}

void setup() {
  Serial.begin(BAUD_RATE);
  delay(1000);

  servoSignalsEnabled = true;
  printHelp();

  Serial.println("Boot test: smooth wing flap.");
  smoothMoveServos(CENTER_US, CENTER_US, moveMs);
  flapBothServos(100);
}

void loop() {
  static String inputLine = "";

  while (Serial.available() > 0) {
    char input = Serial.read();

    if (input == '\n' || input == '\r') {
      handleCommand(inputLine);
      inputLine = "";
    } else {
      inputLine += input;
      if (inputLine.length() > 80) {
        Serial.println("Command too long; clearing input");
        inputLine = "";
      }
    }
  }

  if (servoSignalsEnabled) {
    emitServoFrame(currentServo1Us, currentServo2Us);
  } else {
    delay(10);
  }
}
