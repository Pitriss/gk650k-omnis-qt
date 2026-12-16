#!/usr/bin/env bash
# GK650K Omnis: read-only export of all regions already verified on hardware.
# Never sends configure, write, profile-switch, macro-write or firmware opcodes.
# Python 3 stdlib; runs on Linux through /dev/hidraw (EVision V2 report 0x04).
set -euo pipefail
exec python3 - "$@" <<'PY'
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import select
import stat
import struct
import sys
import time

SCHEMA = 'gk650-ev2-full-readonly-export-v1'
DEVICE = '3299:4EA2'
DEVICE_UDEV = 'HID_ID=0003:00003299:00004EA2'
VENDOR_DESCRIPTOR = bytes.fromhex('06 1c ff 09 92 a1 01 85 04')
REPORT_ID = 4
REPORT_SIZE = 64
READ_CAP = 0x03
READ_CONFIG = 0x05
READ_ASSIGNMENTS = 0x07
READ_RGB = 0x0A
READ_POSITIONS = 0x1B
# command => (total addressable bytes, max request length)
READ_ALLOWLIST = {
    READ_CAP: (7, 7),
    READ_CONFIG: (193, 32),
    READ_ASSIGNMENTS: (378, 56),
    READ_RGB: (3780, 56),
    READ_POSITIONS: (126, 56),
}
BANK_SIZE = 378
BANK_COUNT = 10
KEYS = 126
TIMEOUT = 3.0
PROFILE_BASES = (1, 65, 129)
REGION_ORDER = ('capabilities', 'configuration', 'rgb_banks', 'key_assignments', 'physical_positions')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def packet(command, offset, length):
    if command not in READ_ALLOWLIST:
        raise ValueError('Forbidden non-read HID command 0x%02X' % command)
    limit, chunk = READ_ALLOWLIST[command]
    if (not isinstance(offset, int) or not isinstance(length, int) or
            offset < 0 or length < 1 or length > chunk or offset + length > limit):
        raise ValueError('Invalid read range for command 0x%02X: %d+%d' % (command, offset, length))
    if command == READ_CAP and (offset, length) != (0, 7):
        raise ValueError('Capability read must be offset 0, length 7')
    req = bytearray(REPORT_SIZE)
    req[0] = REPORT_ID
    req[3] = command
    req[4] = length
    struct.pack_into('<H', req, 5, offset)
    struct.pack_into('<H', req, 1, sum(req[3:]) & 0xffff)
    return bytes(req)


def decode_reply(request, reply):
    if len(reply) != REPORT_SIZE or reply[:8] != request[:8]:
        raise ValueError('HID reply length, checksum, echo or status mismatch')
    return reply[8:8 + request[4]]


def locate_device():
    matches = []
    for entry in sorted(Path('/sys/class/hidraw').glob('hidraw*')):
        try:
            uevent = (entry / 'device/uevent').read_text(encoding='utf-8')
            descriptor = (entry / 'device/report_descriptor').read_bytes()
            node = Path('/dev') / entry.name
            if DEVICE_UDEV in uevent and VENDOR_DESCRIPTOR in descriptor and stat.S_ISCHR(node.stat().st_mode):
                matches.append(node)
        except OSError:
            continue
    if len(matches) != 1:
        raise RuntimeError('Expected exactly one GK650K 3299:4EA2 vendor HID; found %s' % matches)
    return matches[0]


class HidReader:
    def __init__(self, fd):
        self.fd = fd

    def __call__(self, command, offset, length):
        req = packet(command, offset, length)
        written = os.write(self.fd, req)  # A read REQUEST, not a data/settings write.
        if written != REPORT_SIZE:
            raise RuntimeError('Short HID output report for read request')
        deadline = time.monotonic() + TIMEOUT
        while time.monotonic() < deadline:
            ready, _, _ = select.select([self.fd], [], [], max(0.0, deadline - time.monotonic()))
            if not ready:
                break
            try:
                reply = os.read(self.fd, REPORT_SIZE)
            except BlockingIOError:
                continue
            # The vendor HID may also deliver independent input reports.
            if len(reply) < 8 or reply[0] != REPORT_ID or reply[3:7] != req[3:7]:
                continue
            return decode_reply(req, reply)
        raise RuntimeError('Timed out on READ 0x%02X offset 0x%04X size %d' % (command, offset, length))


def read_region(query, command, count):
    _, chunk_size = READ_ALLOWLIST[command]
    data = b''.join(query(command, offset, min(chunk_size, count - offset))
                    for offset in range(0, count, chunk_size))
    if len(data) != count:
        raise RuntimeError('Incomplete region READ 0x%02X: got %d/%d' % (command, len(data), count))
    return data


def scan(query, label, progress):
    progress('%s: READ_CAPABILITIES (0x03)' % label)
    capabilities = query(READ_CAP, 0, 7)
    if len(capabilities) != 7 or capabilities[:2] != b'\xaa\x55' or capabilities[5] != KEYS:
        raise RuntimeError('Unexpected device capabilities; refusing further reads')
    progress('%s: READ_CONFIG 193 B (0x05)' % label)
    config = read_region(query, READ_CONFIG, 193)
    if config[0] not in (0, 1, 2):
        raise RuntimeError('Active profile outside 0..2: %d' % config[0])
    banks = []
    for bank in range(BANK_COUNT):
        progress('%s: READ_RGB bank %d/9 (0x0A)' % (label, bank))
        offset = bank * BANK_SIZE
        bank_data = b''.join(query(READ_RGB, offset + pos, min(56, BANK_SIZE - pos))
                             for pos in range(0, BANK_SIZE, 56))
        if len(bank_data) != BANK_SIZE:
            raise RuntimeError('Incomplete RGB bank %d' % bank)
        banks.append(bank_data)
    progress('%s: READ_ASSIGNMENTS 378 B (0x07)' % label)
    assignments = read_region(query, READ_ASSIGNMENTS, 378)
    progress('%s: READ_POSITIONS 126 B (0x1B)' % label)
    positions = read_region(query, READ_POSITIONS, 126)
    # Catch a profile change or a settings update during this long scan.
    config_final = read_region(query, READ_CONFIG, 193)
    if config_final != config:
        raise RuntimeError('Configuration changed during %s scan; refusing mixed export' % label)
    return dict(capabilities=capabilities, configuration=config, rgb_banks=banks,
                key_assignments=assignments, physical_positions=positions)


def collect_twice(query, progress):
    first = scan(query, 'PASS_1', progress)
    second = scan(query, 'PASS_2', progress)
    for region in REGION_ORDER:
        if first[region] != second[region]:
            raise RuntimeError('READBACK_DRIFT: %s differs between two complete scans; no export saved' % region)
    return first


def raw_region(command, offset, data):
    return {'opcode': '0x%02X' % command, 'offset': offset, 'bytes': len(data),
            'sha256': digest(data), 'hex': data.hex()}


def profile_info(config, index):
    base = PROFILE_BASES[index]
    block = config[base:base + 64]
    if len(block) != 64:
        raise RuntimeError('Profile %d incomplete' % index)
    return {
        'index': index,
        'offset': base,
        'bytes': 64,
        'hex': block.hex(),
        'sha256': digest(block),
        'mode_hex': '%02x' % block[0],
        'brightness': block[1],
        'speed': block[2],
        'rollover_hex': '%02x' % block[0x13],
        'polling_hex': '%02x' % block[0x15],
        'selected_rgb_bank': block[0x19],
        'side_led_hex': block[0x1a:0x1d].hex(),
    }


def make_export(raw, timestamp):
    config = raw['configuration']
    rgb_banks = raw['rgb_banks']
    concatenated = raw['capabilities'] + config + b''.join(rgb_banks) + raw['key_assignments'] + raw['physical_positions']
    return {
        'schema': SCHEMA,
        'device': DEVICE,
        'vendor_collection': 'FF1C/0092',
        'report_id': '0x04',
        'captured_utc': timestamp,
        'capture_policy': 'two_matching_passes_read_only',
        'read_only_opcodes': ['0x03', '0x05', '0x07', '0x0A', '0x1B'],
        'regions': {
            'capabilities': raw_region(READ_CAP, 0, raw['capabilities']),
            'configuration': dict(raw_region(READ_CONFIG, 0, config),
                                  active_profile=config[0],
                                  profiles=[profile_info(config, i) for i in range(3)]),
            'rgb_banks': {'opcode': '0x0A', 'bytes_per_bank': BANK_SIZE,
                          'stride': BANK_SIZE,
                          'banks': [dict(index=i,
                                         offset=i * BANK_SIZE,
                                         rgb_hex=bank.hex(),
                                         sha256=digest(bank),
                                         bytes=len(bank))
                                    for i, bank in enumerate(rgb_banks)]},
            'key_assignments': raw_region(READ_ASSIGNMENTS, 0, raw['key_assignments']),
            'physical_positions': raw_region(READ_POSITIONS, 0, raw['physical_positions']),
        },
        'total_binary_bytes': len(concatenated),
        'binary_payload_sha256': digest(concatenated),
        'limitations': [
            'This is an export of verified readable regions, not the entire device flash.',
            'Macros and firmware are not included: their complete read path has not been verified.',
            'No import/restore of these regions has been validated as a complete operation.',
            'Hardware profile activation and key assignment writes remain unverified.',
            'Two matching passes cannot exclude a brief change-and-revert between reads.',
        ],
    }


def checked_region(obj, size, command, offset):
    if not isinstance(obj, dict) or obj.get('opcode') != '0x%02X' % command or obj.get('offset') != offset or obj.get('bytes') != size:
        raise ValueError('Region metadata mismatch for 0x%02X' % command)
    data = bytes.fromhex(obj['hex'])
    if len(data) != size or digest(data) != obj.get('sha256'):
        raise ValueError('Region 0x%02X corrupted or incomplete' % command)
    return data


def validate_export(obj):
    if not isinstance(obj, dict) or obj.get('schema') != SCHEMA or obj.get('device') != DEVICE:
        raise ValueError('Wrong JSON schema or hardware identity')
    if (obj.get('vendor_collection') != 'FF1C/0092' or obj.get('report_id') != '0x04' or
            obj.get('capture_policy') != 'two_matching_passes_read_only' or
            obj.get('read_only_opcodes') != ['0x03', '0x05', '0x07', '0x0A', '0x1B']):
        raise ValueError('Unrecognized capture metadata')
    regions = obj['regions']
    if not isinstance(regions, dict) or set(regions) != set(REGION_ORDER):
        raise ValueError('Missing or unexpected exported region')
    cap = checked_region(regions['capabilities'], 7, READ_CAP, 0)
    if cap[:2] != b'\xaa\x55' or cap[5] != KEYS:
        raise ValueError('Invalid capabilities')
    cobj = regions['configuration']
    config = checked_region(cobj, 193, READ_CONFIG, 0)
    if config[0] not in (0, 1, 2) or cobj.get('active_profile') != config[0]:
        raise ValueError('Active profile mismatch')
    profiles = cobj.get('profiles')
    if not isinstance(profiles, list) or len(profiles) != 3:
        raise ValueError('Missing profile blocks')
    for i, entry in enumerate(profiles):
        if entry != profile_info(config, i):
            raise ValueError('Profile %d inconsistent with raw configuration' % i)
    robj = regions['rgb_banks']
    if (not isinstance(robj, dict) or robj.get('opcode') != '0x0A' or
            robj.get('bytes_per_bank') != BANK_SIZE or robj.get('stride') != BANK_SIZE):
        raise ValueError('Wrong RGB bank layout')
    entries = robj.get('banks')
    if not isinstance(entries, list) or len(entries) != BANK_COUNT:
        raise ValueError('Expected exactly ten RGB banks')
    banks = []
    for i, entry in enumerate(entries):
        if (entry.get('index') != i or entry.get('offset') != BANK_SIZE * i or
                entry.get('bytes') != BANK_SIZE):
            raise ValueError('Wrong RGB bank index, offset or length')
        data = bytes.fromhex(entry['rgb_hex'])
        if len(data) != BANK_SIZE or digest(data) != entry.get('sha256'):
            raise ValueError('RGB bank %d corrupted' % i)
        banks.append(data)
    assignments = checked_region(regions['key_assignments'], 378, READ_ASSIGNMENTS, 0)
    positions = checked_region(regions['physical_positions'], 126, READ_POSITIONS, 0)
    concat = cap + config + b''.join(banks) + assignments + positions
    if (obj.get('total_binary_bytes') != 4484 or len(concat) != 4484 or
            obj.get('binary_payload_sha256') != digest(concat)):
        raise ValueError('Combined payload integrity mismatch')
    return dict(capabilities=cap, configuration=config, rgb_banks=banks,
                key_assignments=assignments, physical_positions=positions)


def load_verified(path):
    obj = json.loads(Path(path).read_text(encoding='utf-8'))
    return obj, validate_export(obj)


def save_new(path, obj):
    # open('x') never overwrites an existing file; filesystem permissions are unchanged.
    created = False
    try:
        with Path(path).open('x', encoding='utf-8') as fd:
            created = True
            json.dump(obj, fd, indent=2, ensure_ascii=False)
            fd.write('\n')
    except BaseException:
        if created:
            Path(path).unlink(missing_ok=True)
        raise


def summarize(raw, prefix='EXPORT'):
    print('%s: active_profile=%d config_sha256=%s' %
          (prefix, raw['configuration'][0], digest(raw['configuration'])), flush=True)
    print('%s: rgb_banks=10 x 378 bytes, keymap=378+126 bytes, cap=7 bytes' % prefix, flush=True)
    print('%s: payload_sha256=%s' %
          (prefix, digest(raw['capabilities'] + raw['configuration'] +
                          b''.join(raw['rgb_banks']) + raw['key_assignments'] + raw['physical_positions'])), flush=True)


def compare_files(a, b):
    _, left = load_verified(a)
    _, right = load_verified(b)
    any_diff = False
    for region in REGION_ORDER:
        if region == 'rgb_banks':
            for i in range(BANK_COUNT):
                x, y = left[region][i], right[region][i]
                count = sum(v != w for v, w in zip(x, y))
                if count:
                    any_diff = True
                print('RGB_BANK_%d: CHANGED_BYTES=%d' % (i, count))
        else:
            x, y = left[region], right[region]
            count = sum(v != w for v, w in zip(x, y))
            if count:
                any_diff = True
            print('%s: CHANGED_BYTES=%d' % (region.upper(), count))
            if region == 'configuration' and count:
                positions = [i for i, (u, v) in enumerate(zip(x, y)) if u != v]
                print('CONFIG_CHANGED_OFFSETS:', ', '.join('0x%03X' % x for x in positions))
    print('COMPARE: %s' % ('DIFFERENT' if any_diff else 'IDENTICAL'))


def self_test():
    for command in (0x01, 0x02, 0x06, 0x09, 0x0B, 0x12, 0x13, 0x1C):
        try:
            packet(command, 0, 1)
        except ValueError:
            pass
        else:
            raise AssertionError('Non-read opcode accepted: 0x%02X' % command)
    for command, offset, length in ((READ_CONFIG, 192, 2), (READ_CONFIG, 0, 33),
                                     (READ_CAP, 0, 6), (READ_RGB, 3780, 1),
                                     (READ_ASSIGNMENTS, 377, 2), (READ_POSITIONS, 126, 1)):
        try:
            packet(command, offset, length)
        except ValueError:
            pass
        else:
            raise AssertionError('Invalid range accepted')
    request = packet(READ_CONFIG, 32, 32)
    assert request[:8] == bytes.fromhex('04 45 00 05 20 20 00 00')
    reply = bytearray(request)
    reply[8:40] = bytes(range(32))
    assert decode_reply(request, bytes(reply)) == bytes(range(32))
    reply[7] = 1
    try:
        decode_reply(request, bytes(reply))
    except ValueError:
        pass
    else:
        raise AssertionError('Device status error accepted')
    config = bytearray(193)
    for i in range(3):
        config[PROFILE_BASES[i]] = 0x14
        config[PROFILE_BASES[i] + 0x19] = i
    data = {
        READ_CAP: bytes.fromhex('aa550000177e30'),
        READ_CONFIG: bytes(config),
        READ_RGB: bytes((i * 11) & 0xff for i in range(BANK_COUNT * BANK_SIZE)),
        READ_ASSIGNMENTS: bytes((i * 7) & 0xff for i in range(378)),
        READ_POSITIONS: bytes(range(126)),
    }
    def synthetic(command, offset, length):
        packet(command, offset, length)
        return data[command][offset:offset + length]
    raw = collect_twice(synthetic, lambda _: None)
    obj = make_export(raw, '2026-11-14T00:00:00+00:00')
    assert validate_export(obj) == raw
    assert len(obj['regions']['rgb_banks']['banks']) == 10
    broken = json.loads(json.dumps(obj))
    broken['regions']['rgb_banks']['banks'][3]['rgb_hex'] = 'ff' + broken['regions']['rgb_banks']['banks'][3]['rgb_hex'][2:]
    try:
        validate_export(broken)
    except ValueError:
        pass
    else:
        raise AssertionError('Corrupt bank was accepted')
    # Drift within a single scan must fail before creating an output file.
    seen = {'config_reads': 0}
    def unstable(command, offset, length):
        if command == READ_CONFIG and offset == 0:
            seen['config_reads'] += 1
            if seen['config_reads'] == 2:
                return b'\x01' + data[READ_CONFIG][1:length]
        return synthetic(command, offset, length)
    try:
        collect_twice(unstable, lambda _: None)
    except RuntimeError as exc:
        assert 'Configuration changed' in str(exc)
    else:
        raise AssertionError('Drift was not detected')
    assert len(data[READ_CAP] + data[READ_CONFIG] + data[READ_RGB] +
               data[READ_ASSIGNMENTS] + data[READ_POSITIONS]) == 4484
    print('SELFTEST OK: 5-opcode read-only whitelist, 190 HID reads, 10 banks, 3 profiles, two-pass integrity, corruption and drift detection; HID unopened')


def main():
    cli = argparse.ArgumentParser(description='GK650K full export of verified readable regions, NO hardware writes')
    mode = cli.add_mutually_exclusive_group(required=True)
    mode.add_argument('--self-test', action='store_true')
    mode.add_argument('--preview', action='store_true')
    mode.add_argument('--capture', action='store_true')
    mode.add_argument('--verify', metavar='SNAPSHOT.json')
    mode.add_argument('--compare', nargs=2, metavar=('BEFORE.json', 'AFTER.json'))
    cli.add_argument('--output', metavar='SNAPSHOT.json', help='destination for --capture; refuses overwriting')
    args = cli.parse_args()
    if args.output and not args.capture:
        cli.error('--output requires --capture')
    if args.self_test:
        self_test()
    elif args.preview:
        print('PREVIEW: no HID opened; no files created')
        print('Target: 3299:4EA2 vendor HID FF1C/0092, report ID 0x04')
        print('READ ONLY: 0x03(7B), 0x05(193B), 0x0A(10x378B), 0x07(378B), 0x1B(126B)')
        print('Two complete passes, 95 HID read requests per pass = 190 requests')
        print('Source regions: 4484 bytes total; not firmware, macros or unverified regions')
        print('NEVER sends 0x01, 0x02, 0x06, 0x09, 0x0B or any settings/firmware write opcode')
    elif args.verify:
        obj, raw = load_verified(args.verify)
        summarize(raw, 'VERIFIED')
        print('VERIFIED: file=%s schema=%s' % (Path(args.verify).resolve(), obj['schema']))
    elif args.compare:
        compare_files(*args.compare)
    else:
        node = locate_device()
        print('DEVICE:', node, flush=True)
        print('READ ONLY: five verified read opcodes; two matching scans required; no hardware settings writes.', flush=True)
        print('Close the Qt editor; any concurrent settings change aborts this export.', flush=True)
        fd = os.open(str(node), os.O_RDWR | os.O_NONBLOCK | getattr(os, 'O_CLOEXEC', 0))
        try:
            raw = collect_twice(HidReader(fd), lambda msg: print(msg, flush=True))
        finally:
            os.close(fd)
        stamp = dt.datetime.now(dt.timezone.utc)
        obj = make_export(raw, stamp.isoformat())
        validate_export(obj)
        output = Path(args.output) if args.output else Path.cwd() / ('gk650-full-export-' + stamp.strftime('%Y%m%dT%H%M%SZ') + '-' + str(os.getpid()) + '.json')
        save_new(output, obj)
        summarize(raw)
        print('SAVED:', output.resolve(), flush=True)
        print('FINISHED: READ_ONLY; no hardware configuration changes were sent.', flush=True)


if __name__ == '__main__':
    try:
        main()
    except (OSError, RuntimeError, ValueError, KeyError, TypeError, IndexError,
            json.JSONDecodeError, KeyboardInterrupt) as exc:
        print('ERROR:', exc, file=sys.stderr, flush=True)
        raise SystemExit(1)
PY
