/* The flasher page's model: which files go where for each of its two
   buttons, and the board partition's image, built here from the wiring the
   way the firmware reads it back. No DOM and no serial port, so the whole of
   it runs under Node for tests/test_web_flasher.js.

   The partition image is the same bytes tools/board_bin.py writes for a
   build and board_config_blob_read() checks at boot: "JRBD", a version, the
   text's length and its CRC-32, little-endian, then board.csv. */
(function (root, factory) {
  'use strict';
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.jradioFlasher = factory();
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';

  const BLOB_MAGIC = [0x4a, 0x52, 0x42, 0x44];  // "JRBD"
  const BLOB_VERSION = 1;
  const BLOB_HEADER = 16;
  const BLOB_MAX = 4096;

  let crcTable = null;

  /* IEEE CRC-32, zlib's - what board_config_crc32() computes. */
  function crc32(bytes) {
    if (crcTable === null) {
      crcTable = new Uint32Array(256);
      for (let n = 0; n < 256; n++) {
        let c = n;
        for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
        crcTable[n] = c >>> 0;
      }
    }
    let crc = 0xffffffff;
    for (let i = 0; i < bytes.length; i++) crc = crcTable[(crc ^ bytes[i]) & 0xff] ^ (crc >>> 8);
    return (crc ^ 0xffffffff) >>> 0;
  }

  function putU32(out, at, value) {
    out[at] = value & 0xff;
    out[at + 1] = (value >>> 8) & 0xff;
    out[at + 2] = (value >>> 16) & 0xff;
    out[at + 3] = (value >>> 24) & 0xff;
  }

  /* board.csv behind its header, as the partition holds it. Throws when the
     text does not fit: a cut file would be refused by the firmware anyway,
     and saying so here says it before anything is written. */
  function boardBlob(csvText) {
    const text = new TextEncoder().encode(csvText);
    if (BLOB_HEADER + text.length > BLOB_MAX) throw new Error('board.csv does not fit in the board partition');
    const out = new Uint8Array(BLOB_HEADER + text.length);
    out.set(BLOB_MAGIC, 0);
    out[4] = BLOB_VERSION & 0xff;
    out[5] = (BLOB_VERSION >>> 8) & 0xff;
    putU32(out, 8, text.length);
    putU32(out, 12, crc32(text));
    out.set(text, BLOB_HEADER);
    return out;
  }

  /* Whether this browser is one to flash from. Having navigator.serial is not
     enough: Firefox has grown one, the page let it through, and a user's
     board came out of it written wrong - the splash blinked once and the
     radio never came up; the same files from Chrome worked. Until its port
     behaves like Chrome's and Edge's, Firefox gets the same notice as a
     browser with no port at all. */
  function serialSupported(nav) {
    if (!nav || !('serial' in nav)) return false;
    return !/Firefox\//.test(String(nav.userAgent || ''));
  }

  /* The build for a display, or null when the site has none for it. */
  function buildFor(manifest, display) {
    if (!manifest || !Array.isArray(manifest.displays)) return null;
    return manifest.displays.includes(display) ? display : null;
  }

  /* What the firmware button writes: everything but the data partition. The
     board partition gets the page's wiring, so the build's own board.bin is
     never among the files - it would be the README board, not this one. */
  function firmwareParts(manifest, display, wiringBlob) {
    const build = buildFor(manifest, display);
    if (build === null) throw new Error(`no firmware for the display ${display}`);
    const offsets = manifest.offsets;
    return [
      {path: 'firmware/bootloader.bin', address: offsets.bootloader},
      {path: 'firmware/partition-table.bin', address: offsets.partition_table},
      {path: 'firmware/ota-data.bin', address: offsets.ota_data},
      {data: wiringBlob, address: offsets.board},
      {path: `firmware/${build}/jradio.bin`, address: offsets.app},
    ];
  }

  /* The partition table as the board has it, read before anything is
     written: 32-byte entries from 0x8000, magic 0x50AA little-endian, up to
     the MD5 entry (0xEBEB) or erased flash. An empty list is a board with no
     table at all - new, or erased. */
  const TABLE_ADDRESS = 0x8000;
  const TABLE_LENGTH = 0xC00;

  function partitionTable(bytes) {
    const entries = [];
    for (let at = 0; at + 32 <= bytes.length; at += 32) {
      const magic = bytes[at] | (bytes[at + 1] << 8);
      if (magic !== 0x50AA) break;
      const u32 = (from) => (bytes[from] | (bytes[from + 1] << 8) | (bytes[from + 2] << 16) |
                             (bytes[from + 3] << 24)) >>> 0;
      let label = '';
      for (let index = at + 12; index < at + 28 && bytes[index] !== 0; ++index) {
        label += String.fromCharCode(bytes[index]);
      }
      entries.push({type: bytes[at + 2], subtype: bytes[at + 3], offset: u32(at + 4),
                    size: u32(at + 8), label});
    }
    return entries;
  }

  /* What writing the firmware does to the data on this board. "fresh": no
     table, nothing to keep. "same": the data partition stays where it is, so
     the settings, the networks and the stations survive the update.
     "moved": v1.6.1 moved it (partitions.csv), and on the new table the old
     data is not where the firmware looks - the radio would come up with
     nothing; the data has to be written as well, and the user's own taken
     out before as a backup. */
  function layoutChange(entries, offsets) {
    if (!Array.isArray(entries) || entries.length === 0) return 'fresh';
    const data = entries.find((entry) => entry.label === 'littlefs');
    if (!data || !offsets) return 'moved';
    return data.offset === offsets.littlefs ? 'same' : 'moved';
  }

  /* What the LittleFS button writes: the data partition, and only it. */
  function littlefsParts(manifest) {
    return [{path: 'firmware/littlefs.bin', address: manifest.offsets.littlefs}];
  }

  /* The whole flash as one file, for a board flashed without the browser -
     esptool's write_flash 0x0, or any tool that takes an image: what the two
     buttons write, each at its own address, and erased flash (0xFF) between
     them, which is what nvs and phy_init hold on a new board. Ends with the
     data partition, so the file is the full 16 MB. */
  function imageParts(manifest, display, wiringBlob) {
    return firmwareParts(manifest, display, wiringBlob).concat(littlefsParts(manifest));
  }

  function mergedImage(files) {
    const sorted = files.slice().sort((a, b) => a.address - b.address);
    let end = 0;
    for (const file of sorted) {
      // Two parts on the same bytes would be a manifest gone wrong, not an image.
      if (file.address < end) throw new Error(`parts overlap at 0x${file.address.toString(16)}`);
      end = file.address + file.data.length;
    }
    const out = new Uint8Array(end).fill(0xff);
    for (const file of sorted) out.set(file.data, file.address);
    return out;
  }

  // Named for what is in it, so two boards' files do not get mixed up.
  function imageName(manifest, display) {
    const version = manifest && manifest.version ? `-${manifest.version}` : '';
    return `jradio${version}-${display}-full.bin`;
  }

  /* A file cut into pieces written one after another, each at its own
     offset. The loader sends compressed data faster than the chip writes
     it, then waits for the chip to finish with a fixed 3 s timeout - the
     Python esptool scales that wait with the size, this loader does not. The
     10 MB file system, almost all of it empty, went over in 28 s while the
     chip was still writing, and the finish timed out on a write that had
     worked. Half a megabyte fixed it for our boards; a user's N16R8 with a
     Macronix flash (id c2 2018) still timed out on the file system's first
     piece - erasing 512 KB of empty pages takes it about 3.2 s. 64 KB is one
     erase block, at most 2 s on that chip by its datasheet, so the finish
     always fits; the cost is a few seconds more on the file system. */
  const PIECE = 64 * 1024;

  function pieces(file, size = PIECE) {
    const out = [];
    for (let at = 0; at < file.data.length; at += size) {
      out.push({data: file.data.subarray(at, Math.min(at + size, file.data.length)),
                address: file.address + at});
    }
    return out;
  }

  /* Where the wiring comes from: the editor's draft on this site when there
     is one, the README board otherwise. The draft is the editor's own
     localStorage entry, read as it is. */
  const DRAFT_KEY = 'jradio.board.csv';

  return {BLOB_HEADER, BLOB_MAX, DRAFT_KEY, PIECE, crc32, boardBlob, buildFor, firmwareParts,
    serialSupported, TABLE_ADDRESS, TABLE_LENGTH, partitionTable, layoutChange,
          littlefsParts, pieces, imageParts, mergedImage, imageName};
});
