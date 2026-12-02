#include <string>

// #include <FS.h>
#include <LittleFS.h>

#include "EspUsbHost.h"

#include <WiFi.h>
#include <esp_now.h>

EspUsbHost usb;
String logName;
bool newData;

typedef struct {
  int32_t logicalMin;
  int32_t logicalMax;
  uint8_t T;
  uint8_t Y;
  uint8_t P;
  uint8_t R;
  uint8_t A;
  uint8_t B;
  uint8_t C;
  uint8_t D;
} gamepadValues;

int normalisedValues[8];

gamepadValues values;

void setup() {
  Serial.begin(115200);

  LittleFS.begin(true);
  newLog();

  WiFi.mode(WIFI_MODE_STA);
  if (esp_now_init() == ESP_OK) {
    logLine("ESP-NOW Initialised.");
  } else {
    logLine("ESP-NOW failed to Initialise.");
  }

  usb.onGamepad([](const EspUsbHostGamepadEvent &event) {
    if (event.fields) {
      storeFields(event);
      newData = true;
    };
  });
}

void loop() {
  if (newData) {
    normaliseValues();

    logLine("Axes");
    logLine(values.T);
    logLine(values.Y);
    logLine(values.P);
    logLine(values.R);
    logLine("Button");
    logLine(values.A);
    logLine(values.B);
    logLine(values.C);
    logLine(values.D);
  }
};

void newLog() {
  logName = "/log_" + String(millis());

  File file = LittleFS.open(logName, FILE_WRITE);
  if (file) {
    String logTitle = "Log at " + String(millis()) + " millis";
    file.println(logTitle);
  };
};

void logLine(auto msg) {
  File log = LittleFS.open(logName, FILE_APPEND);
  if (log) {
    log.println(String(millis()) + " " + String(msg));
  };
}

void storeFields(const EspUsbHostGamepadEvent &event) {
  for (int i = 0; i < event.fieldCount; i++) {
    switch (event.fields->usagePage) {
      case 0x01:
        switch (event.fields->usage) {
          case 0x30:
            values.T = event.fields->value;
            break;

          case 0x31:
            values.Y = event.fields->value;
            break;

          case 0x32:
            values.P = event.fields->value;
            break;

          case 0x35:
            values.R = event.fields->value;
            break;

          default:
            break;
        };
        break;

      case 0x09:
        switch (event.fields->usage) {
          case 0x01:
            values.A = event.fields->value;
            break;

          case 0x02:
            values.B = event.fields->value;
            break;

          case 0x03:
            values.C = event.fields->value;
            break;

          case 0x04:
            values.D = event.fields->value;
            break;

          default:
            break;
        };
        break;

      default:
        break;
    };
  };
};

void normaliseValues() {
  for (i = 2; i < 8; i++) {
    
  }
}