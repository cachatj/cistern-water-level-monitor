#include "node_ota.h"
#include <esp_now.h>
#include <Update.h>

static volatile bool chunkReady = false;
static volatile bool abortReq = false;
static uint32_t chunkOffset = 0;
static uint8_t chunkBuf[OTA_CHUNK_BYTES];
static size_t chunkLen = 0;

void otaHandleRecv(const uint8_t *data, int len) {
  if (len >= 1 && data[0] == 'E') { abortReq = true; return; }
  if (len < 6 || data[0] != 'C' || chunkReady) return;
  memcpy(&chunkOffset, data + 1, 4);
  chunkLen = min((size_t)(len - 5), OTA_CHUNK_BYTES);
  memcpy(chunkBuf, data + 5, chunkLen);
  chunkReady = true;
}

String runEspNowUpdate(const uint8_t *peer, uint32_t size, const char *md5, void (*progress)(int pct)) {
  Serial.printf("OTA: %lu bytes over ESP-NOW, md5 %s\n", (unsigned long)size, md5);
  if (!Update.begin(size, U_FLASH)) return "fail:begin";
  Update.setMD5(md5);

  abortReq = false;
  uint32_t offset = 0;
  int lastPct = -1;
  unsigned long started = millis();
  while (offset < size) {
    bool got = false;
    for (int attempt = 0; attempt < 25 && !got; attempt++) {  // ~10 s per chunk (the panel may be mid e-paper refresh)
      chunkReady = false;
      uint8_t req[5] = {'R'};
      memcpy(req + 1, &offset, 4);
      esp_now_send(peer, req, sizeof(req));
      unsigned long t0 = millis();
      while (millis() - t0 < 400) {
        if (abortReq) { Update.abort(); return "fail:cancelled"; }
        if (chunkReady) {
          if (chunkOffset == offset) { got = true; break; }
          chunkReady = false;  // stale duplicate; keep waiting
        }
        delay(1);
      }
    }
    if (!got) {
      Update.abort();
      return "fail:timeout@" + String(offset);
    }
    size_t want = min((uint32_t)chunkLen, size - offset);
    if (Update.write(chunkBuf, want) != want) {
      Update.abort();
      return "fail:write";
    }
    offset += want;
    chunkReady = false;

    int pct = (int)((uint64_t)offset * 100 / size);
    if (pct != lastPct && pct % 5 == 0) {
      Serial.printf("OTA: %d%%\n", pct);
      if (progress) progress(pct);
      lastPct = pct;
    }
  }

  if (!Update.end(true)) {  // checks the md5
    Serial.printf("OTA: verify failed: %s\n", Update.errorString());
    return String("fail:") + (Update.getError() == UPDATE_ERROR_MD5 ? "md5" : "end");
  }
  Serial.printf("OTA: done in %lu s, restarting\n", (millis() - started) / 1000);
  Serial.flush();
  delay(100);
  ESP.restart();
  return "";  // not reached
}
