#include <Arduino.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <ctype.h>
#include <string.h>

// Bench-only firmware: never connect the relay contacts to live ATS wiring.
#ifndef ATS_RELAY_ACTIVE_HIGH
#define ATS_RELAY_ACTIVE_HIGH 0
#endif

static constexpr uint8_t RELAY_PIN = 4;
static constexpr uint8_t RELAY_ON = ATS_RELAY_ACTIVE_HIGH ? HIGH : LOW;
static constexpr uint8_t RELAY_OFF = ATS_RELAY_ACTIVE_HIGH ? LOW : HIGH;
static bool relayOn = false;
static char line[32];
static size_t length = 0;
static bool overflow = false;

static void printStatus() {
    Serial.printf("relay=%s gpio=%u mode=%s level=%s\n",
                  relayOn ? "ON" : "OFF",
                  static_cast<unsigned>(RELAY_PIN),
                  "OUTPUT",
                  (relayOn ? RELAY_ON : RELAY_OFF) == HIGH ? "HIGH" : "LOW");
}

static void setRelay(bool on) {
    const uint8_t level = on ? RELAY_ON : RELAY_OFF;
    digitalWrite(RELAY_PIN, level); // preload before enabling the output
    pinMode(RELAY_PIN, OUTPUT);
    digitalWrite(RELAY_PIN, level);
    relayOn = on;
    printStatus();
}

static void printMac() {
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) {
        Serial.println("error: could not read Wi-Fi STA MAC");
        return;
    }
    Serial.printf("mac=%02X:%02X:%02X:%02X:%02X:%02X\n",
                  static_cast<unsigned>(mac[0]), static_cast<unsigned>(mac[1]),
                  static_cast<unsigned>(mac[2]), static_cast<unsigned>(mac[3]),
                  static_cast<unsigned>(mac[4]), static_cast<unsigned>(mac[5]));
}

static void printHelp() {
    Serial.println("Commands: on, off, status, mac, help");
}

static void handleCommand(char *command) {
    while (isspace(static_cast<unsigned char>(*command))) ++command;
    char *end = command + strlen(command);
    while (end > command && isspace(static_cast<unsigned char>(end[-1]))) --end;
    *end = '\0';
    for (char *p = command; *p; ++p) {
        *p = static_cast<char>(tolower(static_cast<unsigned char>(*p)));
    }
    if (!*command) return;
    if (strcmp(command, "on") == 0) setRelay(true);
    else if (strcmp(command, "off") == 0) setRelay(false);
    else if (strcmp(command, "status") == 0) printStatus();
    else if (strcmp(command, "mac") == 0) printMac();
    else if (strcmp(command, "help") == 0) printHelp();
    else Serial.println("error: unknown command (try help)");
}

void setup() {
    digitalWrite(RELAY_PIN, RELAY_OFF);
    pinMode(RELAY_PIN, OUTPUT);
    digitalWrite(RELAY_PIN, RELAY_OFF);
    gpio_hold_dis(static_cast<gpio_num_t>(RELAY_PIN));
    Serial.begin(115200);
    Serial.println("ATS relay bench test (no autonomous switching)");
    printStatus();
    printMac();
    printHelp();
}

void loop() {
    while (Serial.available() > 0) {
        const int c = Serial.read();
        if (c < 0) break;
        if (c == '\r' || c == '\n') {
            if (overflow) Serial.println("error: command too long");
            else {
                line[length] = '\0';
                handleCommand(line);
            }
            length = 0;
            overflow = false;
        } else if (!overflow) {
            if (length < sizeof(line) - 1) line[length++] = static_cast<char>(c);
            else overflow = true;
        }
    }
    delay(1);
}
