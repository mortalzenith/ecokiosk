#include <ESP32Servo.h>

// ================= CONFIGURATION =================

const int PIN_ROTATE = 27;
const int PIN_TILT   = 19;
const int PIN_IR     = 34;

const bool IR_ACTIVE_LOW = true;

// Rotation servo positions (home is the centre, sides are either way)
const int ROT_HOME = 90;
const int ROT_A    = 10;    // Plastic / Paper side
const int ROT_B    = 170;   // Metal / Cardboard side

// Tilt servo positions
const int TILT_CENTER = 90;
const int TILT_LEFT   = 55;
const int TILT_RIGHT  = 125;

const int STEP_DELAY_MS = 12;
const unsigned long SETTLE_MS = 800;
const unsigned long DUMP_HOLD_MS = 1500;
const unsigned long COOLDOWN_MS = 1000;

// ==================================================

struct Bin {
  const char* name;
  int rot;
  int tilt;
};

// Four bins = four corners of the square
Bin bins[] = {
  {"plastic",   ROT_A, TILT_LEFT},
  {"paper",     ROT_A, TILT_RIGHT},
  {"metal",     ROT_B, TILT_LEFT},
  {"cardboard", ROT_B, TILT_RIGHT}
};

const int NUM_BINS = sizeof(bins) / sizeof(bins[0]);

enum State {
  IDLE,
  ITEM_READY,
  SORTING
};

State state = IDLE;

Servo rotServo;
Servo tiltServo;

int rotPos = ROT_HOME;
int tiltPos = TILT_CENTER;

unsigned long presentSince = 0;
unsigned long cooldownUntil = 0;

String rx = "";

// ================= IR SENSOR ======================

bool irBlocked() {
  int value = digitalRead(PIN_IR);
  return IR_ACTIVE_LOW ? (value == LOW) : (value == HIGH);
}

// ================= SERVO MOVEMENT =================

void moveSlow(Servo &servo, int &currentPos, int targetPos) {
  targetPos = constrain(targetPos, 0, 180);

  while (currentPos != targetPos) {
    currentPos += (targetPos > currentPos) ? 1 : -1;
    servo.write(currentPos);
    delay(STEP_DELAY_MS);
  }
}

// ================= SORTING ========================

void sortToBin(int index) {
  Serial.print("ROTATING TO: ");
  Serial.println(bins[index].name);

  // Rotate the platform to the selected side
  moveSlow(rotServo, rotPos, bins[index].rot);
  delay(300);

  // Tilt to release the item
  moveSlow(tiltServo, tiltPos, bins[index].tilt);
  delay(DUMP_HOLD_MS);

  // Return tilt servo to center
  moveSlow(tiltServo, tiltPos, TILT_CENTER);
  delay(300);

  // Return rotation platform to its home position
  moveSlow(rotServo, rotPos, ROT_HOME);

  Serial.println("SORT_COMPLETE");
}

// ================= STATUS =========================

void reportState() {
  if (state == IDLE) {
    Serial.println("IDLE");
  } else if (state == ITEM_READY) {
    Serial.println("READY");
  } else {
    Serial.println("SORTING");
  }
}

// ================= SERIAL COMMANDS ================

void handleCommand(String cmd) {
  cmd.trim();
  cmd.toLowerCase();

  if (cmd == "status") {
    reportState();
    return;
  }

  // Direct servo tests, e.g. "rot:30" or "tilt:120"
  if (cmd.startsWith("rot:")) {
    int angle = cmd.substring(4).toInt();
    moveSlow(rotServo, rotPos, angle);
    Serial.print("ROT AT: ");
    Serial.println(rotPos);
    return;
  }
  if (cmd.startsWith("tilt:")) {
    int angle = cmd.substring(5).toInt();
    moveSlow(tiltServo, tiltPos, angle);
    Serial.print("TILT AT: ");
    Serial.println(tiltPos);
    return;
  }

  bool isSort = cmd.startsWith("sort:");
  bool isTest = cmd.startsWith("test:");

  if (!isSort && !isTest) {
    return;
  }

  String binName = cmd.substring(5);
  binName.trim();

  // Real sorting requires an object detected by the IR sensor
  if (isSort && state != ITEM_READY) {
    Serial.println("ERR:no item");
    return;
  }

  if (binName == "reject") {
    Serial.println("ERR:rejected");
    return;
  }

  for (int i = 0; i < NUM_BINS; i++) {
    if (binName == bins[i].name) {

      state = SORTING;
      Serial.println("SORTING");

      sortToBin(i);

      cooldownUntil = millis() + COOLDOWN_MS;
      presentSince = 0;
      state = IDLE;

      Serial.println("DONE");
      Serial.println("IDLE");
      return;
    }
  }

  Serial.print("ERR:unknown bin: ");
  Serial.println(binName);
}

// ================= SETUP ===========================

void setup() {
  Serial.begin(115200);
  pinMode(PIN_IR, INPUT);

  ESP32PWM::allocateTimer(0);
  ESP32PWM::allocateTimer(1);
  ESP32PWM::allocateTimer(2);
  ESP32PWM::allocateTimer(3);

  rotServo.setPeriodHertz(50);
  tiltServo.setPeriodHertz(50);

  rotServo.attach(PIN_ROTATE, 500, 2400);
  tiltServo.attach(PIN_TILT, 500, 2400);

  // Start at home positions
  rotServo.write(ROT_HOME);
  tiltServo.write(TILT_CENTER);
  rotPos = ROT_HOME;
  tiltPos = TILT_CENTER;

  delay(500);

  Serial.println("BOOT");
  Serial.println("IDLE");
}

// ================= MAIN LOOP ======================

void loop() {

  // Read commands from Node.js
  while (Serial.available()) {
    char c = Serial.read();

    if (c == '\n') {
      handleCommand(rx);
      rx = "";
    } else if (c != '\r') {
      if (rx.length() < 100) {
        rx += c;
      }
    }
  }

  // Detect a new object
  if (state == IDLE && millis() > cooldownUntil) {

    if (irBlocked()) {
      if (presentSince == 0) {
        presentSince = millis();
      }

      if (millis() - presentSince >= SETTLE_MS) {
        state = ITEM_READY;
        Serial.println("READY");
      }

    } else {
      presentSince = 0;
    }
  }

  // Reset when the item is removed before sorting
  else if (state == ITEM_READY && !irBlocked()) {
    state = IDLE;
    presentSince = 0;
    Serial.println("IDLE");
  }
}