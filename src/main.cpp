#include <Arduino.h>
#include <ESP32Servo.h>
#include <Wire.h>
#include <DFRobotDFPlayerMini.h>

#define EXPANDER_ADDR 0x38
#define I2C_SDA 21
#define I2C_SCL 22

#define DF_RX_PIN 16
#define DF_TX_PIN 17
#define DF_VOLUME 9
#define DF_TRACK 1
#define DF_MAX_WAIT_MS 120000

#define BUTTON_PIN 36
#define BUTTON_ACTIVE_LEVEL HIGH

#define LED_PIN 19
#define LED_PULSE_PERIOD_MS 1500
#define LED_LEDC_CHANNEL 14

#define LDR_PIN 23
#define LDR_DEBOUNCE_MS 10

#define SERVO_PIN 15
#define SERVO_CLOSED 75
#define SERVO_OPEN 130
#define SERVO_EJECT 50
#define SERVO_STEP_DELAY_MS 15

#define NUM_MOTORS 3
#define STEPS_PER_REV 4096
#define STEPS_PER_EIGHTH (STEPS_PER_REV / 8)
#define STEP_DELAY_US 1500

const uint8_t motorPins[NUM_MOTORS][4] = {
  {26, 25, 33, 32},
  {13, 12, 14, 27},
  {2, 4,5,18}
};

const uint8_t homePins[NUM_MOTORS] = {34, 35, 39};
uint8_t currentPos[NUM_MOTORS] = {0, 0, 0};

Servo servo;
int servoAngle = SERVO_CLOSED;

uint16_t credits = 0;
int ldrRaw = LOW;
int ldrStable = LOW;
uint32_t ldrChangeMs = 0;

const uint8_t targetList[][NUM_MOTORS] = {
  {1, 2, 3},
  {5, 5, 5},
  {0, 4, 6},
  {2, 2, 2}
};




const uint8_t TARGET_LIST_LEN = sizeof(targetList) / sizeof(targetList[0]);
uint8_t targetListIndex = 0;

void pickNextTargets(uint8_t targets[NUM_MOTORS]) {
  for (uint8_t m = 0; m < NUM_MOTORS; m++) {
    targets[m] = targetList[targetListIndex][m];
  }

  targetListIndex = (targetListIndex + 1) % TARGET_LIST_LEN;
}

void ejectCoins(int coins) {
  servo.attach(SERVO_PIN);
  servo.write(SERVO_CLOSED);
  for(int i=0; i<coins;i++){
    servo.write(SERVO_OPEN);
    delay(1000);
    servo.write(SERVO_EJECT);
    delay(1000);
  }
  servo.write(SERVO_CLOSED);
  delay(1000);
  servo.detach();

  
}

HardwareSerial dfSerial(2);
DFRobotDFPlayerMini dfPlayer;
bool dfReady = false;

bool dfSetup() {
  dfSerial.begin(9600, SERIAL_8N1, DF_RX_PIN, DF_TX_PIN);
  delay(1000);   // DFPlayer potrebuje cas na start

  if (!dfPlayer.begin(dfSerial)) {
    Serial.println("DFPlayer: nenalezen nebo chybi SD karta!");
    return false;
  }

  dfPlayer.volume(DF_VOLUME);   // 0 az 30
  Serial.println("DFPlayer OK");
  return true;
}

void startTrack(uint16_t track) {
  if (!dfReady) return;

  dfPlayer.play(track);
  Serial.printf("Prehravam skladbu %u\n", track);
  delay(200);   // dej prehravaci cas, aby zacal
}


int readSwitchPosition() {

  Wire.beginTransmission(EXPANDER_ADDR);
  Wire.write(0xFF);
  uint8_t error = Wire.endTransmission();

  if (error != 0) {
    Serial.println("No answer from expander!");
    return 0;
  }

  Wire.requestFrom(EXPANDER_ADDR, (uint8_t)1);

  if (!Wire.available()) {
    Serial.println("Expander error!");
    return 0;
  }
  uint8_t state = Wire.read();

  bool p0 = state & (1);
  bool p1 = state & (1 << 1);

  if (!p0 && p1) {
    return 1;
  }

  if (p0 && p1) {
    return 2;
  }

  if (p0 && !p1) {
    return 3;
  }

  return 0;

}

void updateCredits() {

  int raw = digitalRead(LDR_PIN);

  if (raw != ldrRaw) {
    ldrRaw = raw;
    ldrChangeMs = millis();
  }

  if (raw != ldrStable &&
      (millis() - ldrChangeMs) >= LDR_DEBOUNCE_MS) {

    ldrStable = raw;

    if (raw == HIGH) {
      credits++;

      Serial.printf(
        "Credit added. Credits: %u\n",
        credits
      );
    }
  }
}

const uint8_t seq[8][4] = {
  {1,0,0,0}, {1,1,0,0},
  {0,1,0,0}, {0,1,1,0},
  {0,0,1,0}, {0,0,1,1},
  {0,0,0,1}, {1,0,0,1}
};

int8_t seqIndex[NUM_MOTORS] = {0, 0, 0};

void ledSetup() {

#if ESP_ARDUINO_VERSION_MAJOR >= 3

  bool ok = ledcAttachChannel(
    LED_PIN,
    5000,
    8,
    LED_LEDC_CHANNEL
  );

  if (ok) {
    Serial.println("LED PWM channel 14 OK");
  } else {
    Serial.println("LED PWM ERROR!");
  }

#else

  ledcSetup(LED_LEDC_CHANNEL, 5000, 8);
  ledcAttachPin(LED_PIN, LED_LEDC_CHANNEL);

  Serial.println("LED PWM channel 14 OK");

#endif
}

void ledWrite(uint8_t duty) {

#if ESP_ARDUINO_VERSION_MAJOR >= 3

  ledcWrite(LED_PIN, duty);

#else

  ledcWrite(LED_LEDC_CHANNEL, duty);

#endif
}
bool buttonPressed() {

  if (digitalRead(BUTTON_PIN) != BUTTON_ACTIVE_LEVEL) {
    return false;
  }

  delay(30);

  return digitalRead(BUTTON_PIN) == BUTTON_ACTIVE_LEVEL;
}
void updateLed() {

  if (credits == 0) {
    ledWrite(0);
    return;
  }

  uint32_t t = millis() % LED_PULSE_PERIOD_MS;
  uint32_t half = LED_PULSE_PERIOD_MS / 2;

  uint32_t level =
    (t < half) ? t : (LED_PULSE_PERIOD_MS - t);

  ledWrite((level * 255) / half);
}

void writeCoils(uint8_t m) {

  for (uint8_t i = 0; i < 4; i++) {
    digitalWrite(
      motorPins[m][i],
      seq[seqIndex[m]][i]
    );
  }
}

void stepMotor(uint8_t m) {
  seqIndex[m] = (seqIndex[m] + 1) & 7;
  writeCoils(m);
}

void releaseMotor(uint8_t m) {

  for (uint8_t i = 0; i < 4; i++) {
    digitalWrite(motorPins[m][i], LOW);
  }
}

void homeAll() {

  bool homed[NUM_MOTORS] = {false, false, false};
  uint8_t homedCount = 0;

  while (homedCount < NUM_MOTORS) {

    for (uint8_t m = 0; m < NUM_MOTORS; m++) {

      if (homed[m]) continue;

      if (digitalRead(homePins[m]) == HIGH) {

        homed[m] = true;
        homedCount++;

        releaseMotor(m);

        Serial.printf("Motor %d homed\n", m + 1);

      } else {

        stepMotor(m);
      }
    }

    delayMicroseconds(STEP_DELAY_US);
  }
}

void waitTrackEnd() {
  if (!dfReady) return;

  uint32_t start = millis();

  while (millis() - start < DF_MAX_WAIT_MS) {
    updateCredits();
    updateLed();

    if (dfPlayer.available()) {
      uint8_t type = dfPlayer.readType();
      if (type == DFPlayerPlayFinished) {
        return;
      }
      if (type == DFPlayerError) {
        Serial.printf("DFPlayer chyba: %d\n", dfPlayer.read());
        return;
      }
    }
    delay(10);
  }
}

void moveAllTo(const uint8_t targets[NUM_MOTORS]) {

  uint32_t remaining[NUM_MOTORS];
  uint8_t eighths[NUM_MOTORS];
  bool anyMoving = false;

  for (uint8_t m = 0; m < NUM_MOTORS; m++) {
    uint8_t target = targets[m] & 7;
    eighths[m] = (target - currentPos[m] + 8) & 7;
    currentPos[m] = target;
  }

   if (eighths[0] == 0) {
    eighths[0] = 8;
  }

  for (uint8_t m = 1; m < NUM_MOTORS; m++) {
    while (eighths[m] < eighths[m - 1]) {
      eighths[m] += 8;
    }
  }

  for (uint8_t m = 0; m < NUM_MOTORS; m++) {
    remaining[m] = (uint32_t)eighths[m] * STEPS_PER_EIGHTH;
    if (remaining[m] > 0) anyMoving = true;
  }

  while (anyMoving) {

    anyMoving = false;

    for (uint8_t m = 0; m < NUM_MOTORS; m++) {

      if (remaining[m] == 0) continue;

      stepMotor(m);
      remaining[m]--;

      if (remaining[m] == 0) {
        releaseMotor(m);
      } else {
        anyMoving = true;
      }
    }

    delayMicroseconds(STEP_DELAY_US);
  }
}

void pickRandomTargets(uint8_t targets[NUM_MOTORS]) {
  for (uint8_t m = 0; m < NUM_MOTORS; m++) {
    targets[m] = random(0, 8);
  }
}

using PickFunc = void (*)(uint8_t[NUM_MOTORS]);

PickFunc pickTargets = pickRandomTargets; 

void setup() {
  Serial.begin(115200);
  servo.setPeriodHertz(50);
  servo.attach(SERVO_PIN);
  servo.write(SERVO_CLOSED);
  delay(1000);
  servo.detach();
  dfReady = dfSetup();
  Wire.begin(I2C_SDA, I2C_SCL);
  pinMode(BUTTON_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);
  ledSetup();
  ledWrite(0);
  ldrRaw = ldrStable = digitalRead(LDR_PIN);
  ldrChangeMs = millis();
  int switchPosition = readSwitchPosition();
  if (switchPosition == 2) {
  pickTargets = pickNextTargets;
  } else {
    pickTargets = pickRandomTargets;
  }

   for (uint8_t m = 0; m < NUM_MOTORS; m++) {

    for (uint8_t i = 0; i < 4; i++) {

      pinMode(motorPins[m][i], OUTPUT);
      digitalWrite(motorPins[m][i], LOW);
    }

    pinMode(homePins[m], INPUT);
  }

  homeAll();
}

void loop() {
  updateCredits();
  updateLed();

  if (credits > 0 && buttonPressed()) {

    credits--;

    Serial.printf(
      "Spin! Credits left: %u\n",
      credits
    );

    uint8_t targets[NUM_MOTORS];
    pickTargets(targets);
    Serial.printf("Pozice: %d %d %d\n", targets[0], targets[1], targets[2]);
    startTrack(1);
    moveAllTo(targets);
    waitTrackEnd();  
    if (targets[0] == targets[1] && targets[1] == targets[2]) {
      Serial.println("VYHRA!");
      ejectCoins(targets[0]);
    }

    while (digitalRead(BUTTON_PIN) == BUTTON_ACTIVE_LEVEL) {

      updateCredits();
      updateLed();

      delay(10);
    }

    delay(50);
  }
  
}