/**
 * EC200U -> Google Sheet logger (Apps Script web app)
 *
 * The modem calls:
 *   https://script.google.com/macros/s/<DEPLOYMENT_ID>/exec?key=<SECRET>&lat=..&lon=..&csq=..
 *
 * Each request appends one row: server timestamp + every query parameter (except key).
 * New parameter names automatically get a new column, so the firmware can add fields
 * later without touching this script.
 *
 * Setup:
 *   1. Create a Google Sheet -> Extensions -> Apps Script -> paste this file.
 *   2. Change SECRET below to your own random string (it must also go in the sketch).
 *   3. Deploy -> New deployment -> type "Web app"
 *        Execute as: Me      Who has access: Anyone
 *   4. Copy the /exec URL. Test it in a browser:
 *        <URL>?key=<SECRET>&lat=12.97&lon=77.59&csq=18
 *      A new row should appear and the page should show "OK".
 *   5. After editing the script, use Deploy -> Manage deployments -> Edit -> New version,
 *      otherwise the /exec URL keeps running the old code.
 */

const SECRET = 'PASTE_YOUR_SECRET_HERE';   // same value as SHEET_KEY in EC200U_UNO/secrets.h
const SHEET_NAME = 'Log';

function doGet(e) {
  return handle_(e);
}

function doPost(e) {
  return handle_(e);
}

function handle_(e) {
  const p = (e && e.parameter) ? e.parameter : {};
  if (p.key !== SECRET) {
    return text_('DENIED');
  }

  const lock = LockService.getScriptLock();
  lock.waitLock(10000);              // two requests at once must not overwrite each other
  try {
    const sheet = getSheet_();
    const headers = getHeaders_(sheet);

    // Add a column for any parameter we haven't seen before
    Object.keys(p).forEach(function (name) {
      if (name !== 'key' && headers.indexOf(name) < 0) {
        headers.push(name);
        sheet.getRange(1, headers.length).setValue(name);
      }
    });

    const row = headers.map(function (h) {
      if (h === 'timestamp') return new Date();
      const v = p[h];
      if (v === undefined || v === '') return '';
      const n = Number(v);
      return isNaN(n) ? v : n;        // store numbers as numbers so charts work
    });
    sheet.appendRow(row);
  } finally {
    lock.releaseLock();
  }
  return text_('OK');
}

function getSheet_() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  let sheet = ss.getSheetByName(SHEET_NAME);
  if (!sheet) {
    sheet = ss.insertSheet(SHEET_NAME);
  }
  if (sheet.getLastRow() === 0) {
    sheet.appendRow(['timestamp']);
    sheet.setFrozenRows(1);
  }
  return sheet;
}

function getHeaders_(sheet) {
  const lastCol = Math.max(sheet.getLastColumn(), 1);
  return sheet.getRange(1, 1, 1, lastCol).getValues()[0]
    .map(function (h) { return String(h); })
    .filter(function (h) { return h !== ''; });
}

function text_(s) {
  return ContentService.createTextOutput(s).setMimeType(ContentService.MimeType.TEXT);
}

/** Run this once from the editor (Run -> testLog) to check the sheet side works. */
function testLog() {
  const r = handle_({ parameter: { key: SECRET, lat: '12.9716', lon: '77.5946', csq: '18' } });
  Logger.log(r.getContent());
}
