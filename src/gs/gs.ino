#include <string>

#include "FS.h"
#include <LittleFS.h>

#include "EspUsbHost.h"

#include <WiFi.h>
#include <esp_now.h>

EspUsbHost usb;
String logName;

typedef struct {
  uint8_t T;
  uint8_t Y;
  uint8_t P;
  uint8_t R;
  uint8_t A;
  uint8_t B;
  uint8_t C;
  uint8_t D;
} gamepadValues;

gamepadValues values;

void setup() {
  Serial.begin(115200);

  LittleFS.begin(true);
  newLog();

  usb.onGamepad([](const EspUsbHostKeyboardEvent &event) {
    if (event.fields) {
        log(event.fields);
    }
  })
}

void loop() {
  delay(500);
};

void newLog() {
  logName = "log_" + std::to_string(millis());
  File file = fs.open(logName, FILE_WRITE);
  if(file) {
    String logTitle = "Log at " + std::to_string(millis()) " millis";
    file.println(logTitle);
  };
};

void log(String msg) {
  File log = fs.open(logName, FILE_APPEND);
    if (file) {
      file.println(msg);
    };  
}