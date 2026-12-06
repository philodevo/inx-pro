# ESP32Drop provenance

Source: https://github.com/s-iwaki-d/ESP32Drop

Revision: `92bdc1221924ca522f3ccbebbd9353612ce5b2d7`, `ESP32Drop/` library directory.
Copyright MIRO; the upstream 0BSD license is retained in `LICENSE`.

This copy comes from the CrossPoint Reader receiver port
(crosspoint-reader/crosspoint-reader#4314, commit `78042e2`), which added bounded
request-metadata parsing, explicit acceptance, streaming archive delivery through a
main-task mailbox, transfer-size limits and checked receiver shutdown. That port
contains only the streaming receiver: the sender, BLE wake-up, buffered archive
delivery, unused certificates and unused status accessors are omitted. C/C++
formatting follows the CrossPoint formatter.

## Inx changes

- **TLS uses the framework's mbedTLS** instead of CrossPoint's patched wolfSSL.
  `airdrop_tls_init()` follows upstream ESP32Drop's mbedTLS server: TLS 1.2 only,
  self-signed P-256 certificate, no client verification, a four-entry session cache,
  and one SSL context reset between connections. Its socket BIO keeps the CrossPoint
  port's non-blocking handshake and blocking, timed HTTP phase. A failed init frees
  everything it took, so the listener's retry does not leak.
- **Memory.** The framework builds mbedTLS with `CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC`.
  Inx overrides `esp_mbedtls_mem_calloc()` (`src/system/MbedtlsPsramAllocator.cpp`)
  so allocations of 4 KiB and up, including the TLS record buffers, go to PSRAM.
  Upstream warns that running out of internal RAM shows up only as the device not
  appearing in the share sheet.
- **Identity.** `scripts/generate_airdrop_identity.py` writes the committed
  `src/airdrop/core/ad_identity.h` with the advertised name ("Inx Picco"). Rerun it
  after changing the name; `--check` reports a stale header.

## Memory and radio

The 16-slot receive ring reserves 25,984 bytes of internal RAM for an active AWDL
session. Allocation failure stops startup. Teardown releases it only after the
workers and Wi-Fi callbacks stop. The radio is exclusive to AWDL on 2.4 GHz
channel 6 while reception is enabled, so Wi-Fi and Bluetooth cannot be used.

Streaming uses 256 KiB of PSRAM for decoded records and at most 512 KiB for
compressed residue. Request metadata is bounded to 512 KiB and freed before the
acceptance dialog and upload.

## Tests

`python3 test/airdrop/run.py` exercises the protocol parsers, request framing,
archive streaming, callback mailbox, approval logic and identity header under
AddressSanitizer and UndefinedBehaviorSanitizer. It needs a host C/C++ compiler.
The CrossPoint port's wolfSSL loopback test is not carried over. Radio
interoperability, the mbedTLS handshake with a real iPhone, and heap headroom
need device tests.
