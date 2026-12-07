# AirDrop on the BOOX Picco (experimental)

Inx can receive files from an iPhone (or Mac) over AirDrop on the Picco. It is only built into the `picco` env
(`-DINX_HAS_AIRDROP=1`), not `picco-recovery` or the other boards.

## Using it

1. On the Picco, open **Device → File Transfer → AirDrop**.
2. On the iPhone, set AirDrop to **Everyone for 10 Minutes** (Control Center or Settings → General → AirDrop).
   Contacts Only does not work: that needs an Apple-signed identity.
3. Share a file and pick **Inx Picco** in the AirDrop row.
4. Tap **Accept** on the Picco (or **Decline**; Back also declines).

Files are saved to `/AirDrop` unless you pick another folder: tap **Folder** on the waiting screen (or press the
secondary button) and choose `/AirDrop`, the SD card root or any folder from the library. The list comes from the
library index, so a folder created since the last library refresh shows up after the next one. The choice is kept
in `/.system/airdrop-folder.txt`; if that folder is later deleted, AirDrop falls back to `/AirDrop`. The screen
shows the current folder ("Saving to …").

A file whose name already exists in the folder is saved as `Name (1).epub`, `Name (2).epub`, … instead of
overwriting. While it arrives it is staged as a hidden `.incoming-N.part` file in the same folder. One transfer is
limited to 30 MiB. The diagnostic log always stays in `/AirDrop`.

While the screen is open, Wi-Fi and Bluetooth are off: AirDrop takes over the radio. Leaving the screen
(Stop, Back, header X, swipe up) turns Bluetooth back on if it was enabled. After ten minutes without a request
or progress the screen closes itself, so the radio does not stay on unattended.

Expect it to be slow. The CrossPoint port measured roughly 6 to 21 KiB/s, so a 3 MB book can take a few minutes.

## How it works

AirDrop runs over Apple Wireless Direct Link (AWDL), Apple's peer-to-peer Wi-Fi. The receiver in
`vendor/esp32drop` implements it on the ESP32-S3 radio: raw 802.11 frames on channel 6, AWDL timing and master
election, a small lwIP IPv6 interface on top, mDNS answers for `_airdrop._tcp`, and an HTTPS server on port
8770 for `/Discover`, `/Ask` and `/Upload`. Uploads are decompressed while they arrive and streamed to the SD
card. The code is ESP32Drop (0BSD) as adapted by the CrossPoint Reader port
(crosspoint-reader/crosspoint-reader#4314). Inx uses the framework's mbedTLS instead of that port's patched
wolfSSL; see `vendor/esp32drop/README.md`.

| Piece | Where |
| --- | --- |
| Screen, consent, SD writes | `src/activity/network/AirDropActivity.cpp` |
| Menu entry | `src/activity/page/SyncActivity.cpp` (File Transfer list) |
| Receiver library | `vendor/esp32drop/` |
| Name shown on the iPhone | `scripts/generate_airdrop_identity.py` → `vendor/esp32drop/src/airdrop/core/ad_identity.h` |
| Menu icon | `scripts/generate_airdrop_icon.py` → `src/images/AirDropIcon.h` |
| Host tests | `python3 test/airdrop/run.py` |

## Memory

- Static internal RAM: about 1.7 KB in the `picco` image while AirDrop is closed (counters, identity, small
  state). The large pieces are allocated only while the screen is open and freed when it closes.
- While open, internal RAM: a 26 KB receive ring, about 8.8 KB of AWDL peer and timing tables and transmit
  staging frames (allocated by `awdl_begin()`, freed by `awdl_end()`), and a 1.4 KB mDNS reply buffer
  (`ad_begin()` / `ad_end()`). Removing the receive tap waits for a running tap call, so that buffer is never
  freed under the frame task.
- While open, PSRAM: the TLS contexts (about 1.7 KB), task stacks, 256 KiB plus up to 512 KiB for decoding. TLS
  record buffers go to PSRAM through `src/system/MbedtlsPsramAllocator.cpp`.
- Flash: about 54 KB.

## Troubleshooting

Each session rewrites `/AirDrop/last-transfer.log` (at most 32 KiB, written every ten seconds and on state
changes). Copy it off before opening AirDrop again. Fields to look at first:

- `tcp`, `tls`, `disc`, `ask`: how far the iPhone got. `tcp=0` means it never connected (discovery or radio);
  `tls` stuck below `tcp` with a non-zero `fail=n/code` is a TLS handshake problem, and `code` is the mbedTLS
  error (negative).
- `q=seen/answered`: mDNS queries that mentioned the Picco and how many were answered.
- `internal`/`largest`: free internal heap and its largest block. Upstream ESP32Drop warns that running out of
  internal RAM shows up only as the device not appearing in the share sheet.
- `rx`/`saved`: compressed bytes received and bytes of the current file written. `sdms` is the slowest SD write.

The serial console also logs `[AIRDROP]` lines with heap figures at each stage.

## Status

Receiving works on the owner's Picco (release 1.3.4.7). Destination folders were added afterwards. Before that
first test, what had been checked:

- The `picco` firmware builds, and the vendored host tests pass under AddressSanitizer and
  UndefinedBehaviorSanitizer.
- The mbedTLS server code compiles against the framework's mbedTLS 3.6.5 headers, and the PSRAM allocator
  override is the one linked into the image.
- Not checked: a TLS handshake against a real client, discovery and transfer with an iPhone, heap headroom,
  repeated start/stop.
