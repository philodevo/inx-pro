"""Decode the compiled discovery/Ask bytes and check the committed header is current."""
from pathlib import Path
import os
import plistlib
import shlex
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
subprocess.run([sys.executable, str(ROOT / 'scripts/generate_airdrop_identity.py'), '--check'], check=True)
with tempfile.TemporaryDirectory(prefix='airdrop-identity-') as directory:
    root = Path(directory)
    source = root / 'identity.c'
    source.write_text('''
#include <stdio.h>
#include "vendor/esp32drop/src/airdrop/core/ad_identity.h"
int main(void) {
  unsigned char sizes[] = {sizeof(AD_DISC_BODY) >> 8, sizeof(AD_DISC_BODY) & 255,
                           sizeof(AD_ASK_BODY) >> 8, sizeof(AD_ASK_BODY) & 255};
  fwrite(sizes, 1, 4, stdout);
  fwrite(AD_DISC_BODY, 1, sizeof(AD_DISC_BODY), stdout);
  fwrite(AD_ASK_BODY, 1, sizeof(AD_ASK_BODY), stdout);
  fputs(AD_RECEIVER_NAME, stderr);
}
''')
    exe = root / 'identity'
    subprocess.run(shlex.split(os.environ.get('CC', 'cc')) + ['-I' + str(ROOT), str(source), '-o', str(exe)],
                   check=True)
    result = subprocess.run([str(exe)], check=True, capture_output=True)
    data, name = result.stdout, result.stderr.decode()
    assert name == 'Inx Picco', name
    disc_len, ask_len = struct.unpack('!HH', data[:4])
    assert len(data) == 4 + disc_len + ask_len
    expected = {'ReceiverComputerName': name, 'ReceiverModelName': 'M5Stack'}
    assert plistlib.loads(data[4 + disc_len:]) == expected
    expected['ReceiverMediaCapabilities'] = b'{"Version":1}'
    assert plistlib.loads(data[4:4 + disc_len]) == expected
print('Generated identity: name, plist types and fields passed')
