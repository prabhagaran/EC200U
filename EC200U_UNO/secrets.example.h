// Copy this file to secrets.h (same folder) and fill in your own values.
// secrets.h is git-ignored: anyone with both values can add rows to your sheet.
#pragma once
#include <avr/pgmspace.h>

// Apps Script web-app URL (Deploy -> New deployment -> Web app), ending in /exec
const char SHEET_URL[] PROGMEM = "https://script.google.com/macros/s/PASTE_DEPLOYMENT_ID_HERE/exec";

// Must match SECRET in GoogleSheet/Code.gs
const char SHEET_KEY[] PROGMEM = "PASTE_YOUR_SECRET_HERE";
