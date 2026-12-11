// Firmware update pulled from the CrowPanel over ESP-NOW, chunk by chunk.
// No router involved: works even when the two boards sit on different subnets.
//
// Protocol (all unicast between the node and the CrowPanel):
//   node  -> panel  'R' + uint32 offset             request the chunk at offset
//   panel -> node   'C' + uint32 offset + <=240 B    chunk data
//   panel -> node   'E'                              no update available (abort)
#pragma once
#include <Arduino.h>

const size_t OTA_CHUNK_BYTES = 240;

// Call from the ESP-NOW receive callback for packets starting with 'C' or 'E'.
void otaHandleRecv(const uint8_t *data, int len);

// Downloads `size` bytes from `peer` and flashes them, verifying `md5`. ESP-NOW
// must already be running on the panel's channel with `peer` added. Restarts
// on success (never returns). On failure returns a short reason for the next
// report, e.g. "fail:md5" or "fail:timeout@123360". progress(pct) is optional.
String runEspNowUpdate(const uint8_t *peer, uint32_t size, const char *md5,
                       void (*progress)(int pct) = nullptr);
