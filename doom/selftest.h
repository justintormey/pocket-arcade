// Serial 'l': the board plays phone against its own web server, because the Mac cannot join its Wi-Fi.
// Run it from the menu. The bad file must not touch the loaded game. 'L' tests whole uploads and replaces the loaded game.
#pragma once
#include <NetworkClient.h>

String testHttp(const char *head, const uint8_t *body, int n) {
  NetworkClient h; String got;
  if (!h.connect(IPAddress(127, 0, 0, 1), 80)) return "no connection";
  h.printf("%s HTTP/1.1\r\nHost: x\r\nContent-Length: %d\r\n\r\n", head, n);
  if (n) h.write(body, n);
  uint32_t t = millis();
  while (millis() - t < 4000 && (h.connected() || h.available())) { while (h.available()) got += (char)h.read(); delay(2); }
  h.stop();
  return got;
}

bool testWs(NetworkClient &w) {
  String up;
  if (!w.connect(IPAddress(127, 0, 0, 1), 80)) return false;
  w.print("GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
          "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n");
  uint32_t t = millis();
  while (millis() - t < 1000 && up.indexOf("\r\n\r\n") < 0) { while (w.available() && up.indexOf("\r\n\r\n") < 0) up += (char)w.read(); delay(2); }
  return up.startsWith("HTTP/1.1 101");
}

String testAsk(NetworkClient &w, char c) {             // one message, and the text that came back
  const uint8_t f[] = {0x81, 0x81, 0, 0, 0, 0, (uint8_t)c};
  String s;
  while (w.available()) w.read();
  w.write(f, sizeof f); delay(250);
  while (w.available()) { char ch = w.read(); if (ch >= 32 && ch < 127) s += ch; }
  return s;
}

String testRom(int send) {                             // a made-up 64 KB game, cut off after `send` bytes, while a phone keeps asking
  NetworkClient h, w; String got, second; uint8_t b[1024]; int asked = 0, answered = 0;
  if (!testWs(w) || !h.connect(IPAddress(127, 0, 0, 1), 80)) return "no connection";
  h.print("POST /rom?name=Dr%2E%20Robot"); for (int i = 0; i < 90; i++) h.print("%2E");   // a long name with full stops
  h.print(" HTTP/1.1\r\nHost: x\r\nContent-Length: 65536\r\n\r\n");
  for (int at = 0; at < send; at += sizeof b) {
    for (int i = 0; i < (int)sizeof b; i++) b[i] = i * 7 + at / 1024;
    if (!at) {
      memset(b + 0x100, 0, 0x50); memcpy(b + 0x104, "\xCE\xED\x66\x66", 4); b[0x148] = 1;
      for (int i = 0x134; i < 0x14D; i++) b[0x14D] -= b[i] + 1;
    }
    h.write(b, sizeof b);
    if (at % 8192 == 0) { asked++; answered += testAsk(w, '?').indexOf("\"load\"") > 0; }
    if (at == 8192) second = testHttp("POST /rom?name=second.gb", (const uint8_t *)PAGE, 5000);
  }
  if (send < 65536) h.stop();
  uint32_t t = millis();
  while (millis() - t < 8000 && (h.connected() || h.available())) { while (h.available()) got += (char)h.read(); delay(2); }
  delay(send < 65536 ? 500 : 0);
  got += " asked " + String(asked) + ", said loading " + String(answered) + ", then " + testAsk(w, '?') + "\n  a second one meanwhile: " + second;
  h.stop(); w.stop();
  return got;
}

void phoneSelfTestRom(void *) {
  String broken = testRom(24576), whole = testRom(65536);
  {
    SerialLock l;
    Serial.printf("TEST broken: %s\nTEST whole: %s\nTEST end\n", broken.c_str(), whole.c_str());
  }
  vTaskDelete(nullptr);
}

void phoneSelfTest(void *) {
  String page = testHttp("GET /", nullptr, 0);
  uint8_t junk[600] = {1, 2, 3};
  String bad = testHttp("POST /rom?name=not%20a%20game.gb", junk, sizeof junk);
  NetworkClient a, b;
  bool one = testWs(a);
  String sa = testAsk(a, '?');
  bool two = testWs(b);
  String sb = testAsk(b, '?'), old = testAsk(a, '?');  // the newest phone wins
  {
    SerialLock l;
    Serial.printf("TEST page %s, %u bytes\nTEST bad file: %s\n", page.indexOf("</html>") > 0 ? "ok" : "FAIL", page.length(), bad.c_str());
    Serial.printf("TEST first phone %d: %s\nTEST second phone %d: %s\nTEST first phone again: %s\nTEST end\n", one, sa.c_str(), two, sb.c_str(), old.c_str());
  }
  a.stop(); b.stop();
  vTaskDelete(nullptr);
}
