/*
 * Quectel EC200U-CN on the KTRON KSTM2365 board  <->  Arduino UNO over the MAIN UART
 * Logs GNSS position + network status to a Google Sheet over LTE (HTTPS GET to an
 * Apps Script web app, see GoogleSheet/Code.gs). URL and key live in secrets.h.
 *
 * Wiring (bench-verified 2026-12-03):
 *   KTRON J1.VDD  <-  UNO 5V   (logic reference for the board's onboard level shifter)
 *   KTRON J1.GND  <-  UNO GND
 *   KTRON J1.RX   <-  UNO D11  (SoftwareSerial TX)
 *   KTRON J1.TX   ->  UNO D10  (SoftwareSerial RX)
 *   J1 STA, NET, DTR, RI, RST, PWR: not connected
 *
 * Power: external 5-12 V / >= 2 A adapter on KTRON J2.VCC / J2.GND, GND common with the UNO.
 *   Never power the board from the UNO 5V pin. The board's own LDO makes VBAT, and the
 *   module powers on by itself (NET LED blinks), so no PWRKEY control is needed.
 *
 * SoftwareSerial is unreliable at 115200 RX on a 16 MHz UNO, so on first run the sketch
 * blind-sends AT+IPR=9600;&W at the factory 115200 baud, then talks at 9600 from then on.
 *
 * Serial Monitor: 115200 baud, "Both NL & CR". Each typed line is buffered and sent to the
 * module as one AT command. Type LOG to upload a row immediately.
 *
 * No Arduino String objects: the UNO has 2 KB of RAM, so all parsing uses fixed char buffers.
 */

#include <SoftwareSerial.h>
#include "secrets.h"

const uint8_t PIN_MODEM_RX = 10;   // <- KTRON J1.TX
const uint8_t PIN_MODEM_TX = 11;   // -> KTRON J1.RX

const long MODEM_BAUD_FACTORY = 115200;
const long MODEM_BAUD_WORKING = 9600;

#define APN "airtelgprs.com"                       // Airtel India (read from AT+COPS?)
const unsigned long LOG_INTERVAL_MS = 60000UL;     // one sheet row per minute

SoftwareSerial modem(PIN_MODEM_RX, PIN_MODEM_TX);

// ---------- response buffer ----------
char rx[160];                       // text of the last modem response
uint8_t rxLen = 0;

// Collect modem output into rx until a complete line contains okTok (returns 1),
// a complete line contains ERROR (returns -1), or the timeout passes (returns 0).
// Waiting for the end of the line keeps "+CME ERROR: <n>" codes intact.
int8_t waitResp(const char *okTok, unsigned long timeoutMs) {
  rxLen = 0; rx[0] = '\0';
  unsigned long t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (modem.available()) {
      char c = modem.read();
      Serial.write(c);
      if (rxLen >= sizeof(rx) - 1) {              // keep the newest text
        memmove(rx, rx + 64, rxLen - 64);
        rxLen -= 64;
      }
      rx[rxLen++] = c; rx[rxLen] = '\0';
      if (c == '\n') {
        if (strstr(rx, okTok)) return 1;
        if (strstr(rx, "ERROR")) return -1;
      }
    }
  }
  return 0;
}

void drainModem() {                 // pass stray URCs to the PC instead of losing them
  while (modem.available()) Serial.write(modem.read());
}

int8_t sendCmd(const __FlashStringHelper *cmd, const char *okTok = "OK",
               unsigned long timeoutMs = 1000) {
  drainModem();
  Serial.print(F(">> ")); Serial.println(cmd);
  modem.print(cmd); modem.print('\r');
  return waitResp(okTok, timeoutMs);
}

int8_t sendCmd(const char *cmd, const char *okTok = "OK", unsigned long timeoutMs = 1000) {
  drainModem();
  Serial.print(F(">> ")); Serial.println(cmd);
  modem.print(cmd); modem.print('\r');
  return waitResp(okTok, timeoutMs);
}

bool modemAlive() {
  return sendCmd(F("AT"), "OK", 500) == 1;
}

// ---------- bring-up ----------
void lockBaudTo9600() {
  // Try working baud first
  modem.begin(MODEM_BAUD_WORKING);
  if (modemAlive()) return;

  // Fall back: blind-send IPR change at factory 115200 (TX is OK at 115200, RX is not)
  Serial.println(F("Switching module baud 115200 -> 9600 (saved with &W)"));
  modem.begin(MODEM_BAUD_FACTORY);
  for (int i = 0; i < 3; i++) { modem.print(F("AT\r")); delay(200); }
  modem.print(F("AT+IPR=9600;&W\r"));
  delay(500);
  modem.begin(MODEM_BAUD_WORKING);
  delay(200);
}

void setupModem() {
  sendCmd(F("ATE0"));                              // echo off
  sendCmd(F("AT+IFC=0,0"));                        // no HW flow control (RTS/CTS not wired)
  sendCmd(F("AT+QURCCFG=\"urcport\",\"uart1\""));  // URCs to main UART instead of USB
  sendCmd(F("ATI"));
  sendCmd(F("AT+CPIN?"));
  sendCmd(F("AT+CSQ"));
  sendCmd(F("AT+CREG?"));

  // GNSS (stand-alone)
  sendCmd(F("AT+QGPSCFG=\"outport\",\"none\""));   // don't spam NMEA onto the UART
  sendCmd(F("AT+QGPS=1"));                         // 504 = already on, fine
}

void setupData() {
  sendCmd(F("AT+QICSGP=1,1,\"" APN "\",\"\",\"\",1"));  // PDP context 1, IPv4
  sendCmd(F("AT+QHTTPCFG=\"contextid\",1"));
  sendCmd(F("AT+QHTTPCFG=\"responseheader\",0"));
  sendCmd(F("AT+QHTTPCFG=\"sslctxid\",1"));
  sendCmd(F("AT+QSSLCFG=\"sslversion\",1,4"));     // any TLS version
  sendCmd(F("AT+QSSLCFG=\"ciphersuite\",1,0xFFFF"));
  sendCmd(F("AT+QSSLCFG=\"seclevel\",1,0"));       // no server-certificate check
  sendCmd(F("AT+QSSLCFG=\"sni\",1,1"));            // Google needs SNI
}

// Make sure PDP context 1 has an IP address. Activation can take a while on first use.
bool ensureData() {
  if (sendCmd(F("AT+QIACT?")) == 1 && strstr(rx, "+QIACT: 1,1")) return true;
  return sendCmd(F("AT+QIACT=1"), "OK", 150000UL) == 1;
}

// ---------- readings ----------
char lat[16] = "";
char lon[16] = "";
int csq = 99;
int creg = 0;

// Copy the text between p and the next ',' (or end of line) into out.
const char *copyField(const char *p, char *out, uint8_t outSize) {
  uint8_t i = 0;
  while (*p && *p != ',' && *p != '\r' && *p != '\n') {
    if (i < outSize - 1) out[i++] = *p;
    p++;
  }
  out[i] = '\0';
  return (*p == ',') ? p + 1 : p;
}

void readGnss() {
  lat[0] = lon[0] = '\0';
  int8_t r = sendCmd(F("AT+QGPSLOC=2"), "OK", 1500);
  char *p = strstr(rx, "+QGPSLOC:");
  if (r == 1 && p) {
    // +QGPSLOC: <UTC>,<lat>,<lon>,<HDOP>,<alt>,<fix>,<COG>,<spkm>,<spkn>,<date>,<nsat>
    char utc[12];
    const char *q = copyField(p + 10, utc, sizeof(utc));
    q = copyField(q, lat, sizeof(lat));
    copyField(q, lon, sizeof(lon));
    Serial.print(F("LAT=")); Serial.print(lat);
    Serial.print(F("  LON=")); Serial.println(lon);
  } else if (strstr(rx, "505")) {               // GNSS off, e.g. after a module reboot
    sendCmd(F("AT+QGPS=1"));
  }
}

void readNetwork() {
  csq = 99; creg = 0;
  if (sendCmd(F("AT+CSQ")) == 1) {
    char *p = strstr(rx, "+CSQ:");
    if (p) csq = atoi(p + 5);
  }
  if (sendCmd(F("AT+CREG?")) == 1) {
    char *p = strstr(rx, "+CREG:");
    if (p && (p = strchr(p, ','))) creg = atoi(p + 1);
  }
}

// ---------- Google Sheet upload ----------
char url[256];

bool sheetConfigured() {
  strcpy_P(url, SHEET_URL);                       // SHEET_URL is in flash: copy it to RAM first
  return strstr_P(url, PSTR("PASTE_")) == NULL;
}

void buildUrl() {
  strcpy_P(url, SHEET_URL);
  strcat_P(url, PSTR("?key="));
  strcat_P(url, SHEET_KEY);
  size_t n = strlen(url);
  snprintf_P(url + n, sizeof(url) - n, PSTR("&lat=%s&lon=%s&csq=%d&creg=%d&up=%lu"),
             lat, lon, csq, creg, millis() / 1000UL);
}

bool postToSheet() {
  if (!ensureData()) { Serial.println(F("Sheet: no data connection")); return false; }

  buildUrl();
  char cmd[28];
  snprintf_P(cmd, sizeof(cmd), PSTR("AT+QHTTPURL=%u,30"), (unsigned)strlen(url));
  if (sendCmd(cmd, "CONNECT", 5000) != 1) { Serial.println(F("Sheet: URL rejected")); return false; }
  modem.print(url);                               // URL is not echoed, so the key stays off the monitor
  if (waitResp("OK", 5000) != 1) { Serial.println(F("Sheet: URL not accepted")); return false; }

  if (sendCmd(F("AT+QHTTPGET=80"), "OK", 5000) != 1) { Serial.println(F("Sheet: GET refused")); return false; }
  if (waitResp("+QHTTPGET:", 85000UL) != 1) { Serial.println(F("Sheet: no HTTP result")); return false; }

  // +QHTTPGET: <err>,<httpcode>[,<length>]
  char *p = strstr(rx, "+QHTTPGET:");
  int err = p ? atoi(p + 10) : -1;
  int code = 0;
  if (p && (p = strchr(p, ','))) code = atoi(p + 1);
  // Bench (2026-12-03): Apps Script answers 200 with body "OK" (302 also accepted).
  // A wrong key also gives 200, with body "DENIED": check with AT+QHTTPREAD=80 if rows are missing.
  bool ok = (err == 0) && (code == 200 || code == 302);
  Serial.print(ok ? F("Sheet: row logged (HTTP ") : F("Sheet: FAILED (err "));
  Serial.print(ok ? code : err);
  if (!ok) { Serial.print(F(", HTTP ")); Serial.print(code); }
  Serial.println(')');
  return ok;
}

uint8_t failCount = 0;

void logOnce() {
  readGnss();
  readNetwork();
  if (!sheetConfigured()) {
    Serial.println(F("Sheet: set SHEET_URL in secrets.h to enable logging"));
    return;
  }
  if (postToSheet()) {
    failCount = 0;
  } else if (++failCount >= 3) {                  // module may have rebooted: redo setup
    Serial.println(F("3 failures in a row: re-initialising modem"));
    failCount = 0;
    setupModem();
    setupData();
  }
}

// ---------- Serial Monitor -> modem, one whole line at a time ----------
// Passing bytes through one by one loses characters: SoftwareSerial TX blocks interrupts
// for ~1 ms per byte, while the PC sends a byte every 87 us at 115200.
char lineBuf[96];
uint8_t lineLen = 0;

void handleSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (lineLen == 0) continue;
      lineBuf[lineLen] = '\0';
      lineLen = 0;
      if (strcasecmp_P(lineBuf, PSTR("LOG")) == 0) {
        logOnce();
      } else {
        modem.print(lineBuf);
        modem.print('\r');
      }
    } else if (c == 0x1A) {                       // Ctrl+Z (end of SMS text) goes straight through
      lineBuf[lineLen] = '\0';
      modem.print(lineBuf);
      modem.write((uint8_t)0x1A);
      lineLen = 0;
    } else if (lineLen < sizeof(lineBuf) - 1) {
      lineBuf[lineLen++] = c;
    }
  }
}

// ---------- main ----------
bool modemOk = false;
unsigned long lastLog = 0;

void setup() {
  Serial.begin(115200);
  Serial.println(F("\nEC200U <-> UNO bring-up"));

  delay(6000);                                    // module UART is active ~4 s after it boots
  lockBaudTo9600();

  if (!modemAlive()) {
    Serial.println(F("No response. Check: NET LED blinking, J1.VDD = 5 V, common GND, swap D10/D11."));
    return;
  }
  modemOk = true;
  setupModem();
  setupData();
  lastLog = millis() - LOG_INTERVAL_MS;           // first row right away
  Serial.println(F("Logger ready. Type AT commands, or LOG to upload now."));
}

void loop() {
  handleSerial();
  drainModem();

  if (modemOk && millis() - lastLog >= LOG_INTERVAL_MS) {
    lastLog = millis();
    logOnce();
  }
}
