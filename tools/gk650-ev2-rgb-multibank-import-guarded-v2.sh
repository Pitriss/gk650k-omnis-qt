#!/usr/bin/env bash
# GK650K 3299:4EA2 EVision V2. Guarded multi-RGB-bank restore from validated full export.
# --dry-run is read-only. --apply is the ONLY mode allowing 0x01/0x0B/0x02.
# Never writes configuration, key assignments, physical positions, macros or firmware.
set -euo pipefail
exec python3 - "$@" <<'PY'
import argparse
import datetime
import fcntl
import hashlib
import json
import os
from pathlib import Path
import pwd
import select
import signal
import stat
import struct
import subprocess
import sys
import tempfile
import time

DEVICE = '3299:4EA2'
DEVICE_UDEV = 'HID_ID=0003:00003299:00004EA2'
VENDOR_DESCRIPTOR = bytes.fromhex('06 1c ff 09 92 a1 01 85 04')
SCHEMA = 'gk650-ev2-full-readonly-export-v1'
REPORT_ID, REPORT_SIZE = 4, 64
BANK_COUNT, BANK_BYTES, MAX_PAYLOAD = 10, 378, 56
READ_RGB, BEGIN, END, WRITE_RGB = 0x0A, 0x01, 0x02, 0x0B
TIMEOUT = 3.0
DEFAULT_EXPORTER = Path.cwd() / 'gk650-ev2-full-export-readonly-v1.sh'
REGIONS = ('capabilities', 'configuration', 'rgb_banks', 'key_assignments', 'physical_positions')

class ImportErrorSafe(Exception):
    pass


def require(test, message):
    if not test:
        raise ImportErrorSafe(message)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def readonly_exporter(exporter, args):
    require(exporter.is_file(), 'Missing companion exporter: ' + str(exporter))
    proc = subprocess.run(['bash', str(exporter), *map(str, args)], text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          timeout=120, check=False)
    if proc.returncode:
        raise ImportErrorSafe('Read-only exporter failed: ' + (proc.stderr + '\n' + proc.stdout).strip())
    return proc.stdout


def verified_snapshot(path, exporter):
    before = path.read_bytes()
    result = readonly_exporter(exporter, ['--verify', str(path)])
    require('VERIFIED: payload_sha256=' in result and 'VERIFIED: file=' in result,
            'Exporter did not confirm verified snapshot')
    require(path.read_bytes() == before, 'JSON changed during validation')
    obj = json.loads(before.decode('utf-8'))
    require(obj.get('schema') == SCHEMA and obj.get('device') == DEVICE,
            'Invalid export schema or device')
    r = obj['regions']
    raw = {
        'capabilities': bytes.fromhex(r['capabilities']['hex']),
        'configuration': bytes.fromhex(r['configuration']['hex']),
        'rgb_banks': [bytes.fromhex(x['rgb_hex']) for x in r['rgb_banks']['banks']],
        'key_assignments': bytes.fromhex(r['key_assignments']['hex']),
        'physical_positions': bytes.fromhex(r['physical_positions']['hex']),
    }
    require((len(raw['capabilities']), len(raw['configuration']),
             len(raw['key_assignments']), len(raw['physical_positions'])) == (7,193,378,126),
            'Unexpected region sizes')
    require(len(raw['rgb_banks']) == BANK_COUNT and
            all(len(b) == BANK_BYTES for b in raw['rgb_banks']), 'RGB bank layout invalid')
    require(obj['binary_payload_sha256'] == sha256(
        raw['capabilities'] + raw['configuration'] + b''.join(raw['rgb_banks']) +
        raw['key_assignments'] + raw['physical_positions']), 'Combined SHA mismatch')
    return raw, before


def capture_verified(exporter, output):
    result = readonly_exporter(exporter, ['--capture', '--output', str(output)])
    require('FINISHED: READ_ONLY;' in result and 'SAVED:' in result,
            'Read-only exporter did not finish cleanly')
    return verified_snapshot(output, exporter)[0]


def parse_banks(raw):
    if raw == 'all':
        return tuple(range(BANK_COUNT))
    parts = raw.split(',')
    require(parts and all(p and p.isascii() and p.isdecimal() for p in parts),
            'Use --banks 0,3,9 or --banks all (no empty entries)')
    values = [int(p, 10) for p in parts]
    require(all(0 <= x < BANK_COUNT for x in values), 'RGB banks must be 0..9')
    require(len(set(values)) == len(values), 'Duplicate bank number in --banks')
    return tuple(sorted(values))


def differences_except_banks(baseline, live, banks):
    issues = []
    allowed = set(banks)
    for region in REGIONS:
        if region == 'rgb_banks':
            for i in range(BANK_COUNT):
                if i not in allowed and baseline[region][i] != live[region][i]:
                    issues.append('RGB_BANK_%d' % i)
        elif baseline[region] != live[region]:
            issues.append(region.upper())
    return issues


def changed_banks(baseline, current, selected):
    return [bank for bank in selected
            if baseline['rgb_banks'][bank] != current['rgb_banks'][bank]]


def changed_slots(a, b):
    return [n for n in range(BANK_BYTES // 3) if a[n*3:n*3+3] != b[n*3:n*3+3]]


def compare_all(a, b):
    return all(a[k] == b[k] for k in REGIONS)


def expected_after(before, bank, target):
    result = dict(before)
    result['rgb_banks'] = list(before['rgb_banks'])
    result['rgb_banks'][bank] = target
    return result


def restore_multiple_banks(plan, baseline, original, capture, writer):
    """Apply sequentially with full readback after each; roll back attempted banks in reverse."""
    attempted = []
    expected = original
    try:
        for bank in plan:
            attempted.append(bank)  # Include this bank even if its write fails halfway.
            print('BEGIN_CONFIGURE 0x01 bank=%d' % bank, flush=True)
            writer(bank, baseline['rgb_banks'][bank])
            print('END_CONFIGURE 0x02 bank=%d' % bank, flush=True)
            expected = expected_after(expected, bank, baseline['rgb_banks'][bank])
            print('POSTCHECK: bank=%d; two full READ-ONLY scans' % bank, flush=True)
            actual = capture('after-bank-%d' % bank)
            require(compare_all(actual, expected),
                    'Post-write full snapshot mismatch after bank %d' % bank)
            print('BANK_%d_RESTORED: 378 bytes and all other regions verified' % bank, flush=True)
        print('RESTORED: selected RGB banks match baseline, all other regions unchanged', flush=True)
        return
    except BaseException as exc:
        print('IMPORT_ERROR:', str(exc), flush=True)
        print('ROLLBACK: attempt original banks in reverse order:',
              ','.join(str(x) for x in reversed(attempted)), flush=True)
        failed = []
        for bank in reversed(attempted):
            try:
                print('ROLLBACK_WRITE: bank=%d original 378 bytes' % bank, flush=True)
                writer(bank, original['rgb_banks'][bank])
            except BaseException as rollback_exc:
                failed.append((bank, str(rollback_exc)))
                print('ROLLBACK_WRITE_FAILED: bank=%d: %s' % (bank, rollback_exc), flush=True)
        try:
            recovered = capture('rollback-verification')
            require(compare_all(recovered, original),
                    'Complete 4484-byte snapshot differs from pre-import backup')
            if failed:
                print('ROLLBACK_WARNING: write errors occurred; final full-state readback nevertheless matches',
                      flush=True)
            print('ROLLBACK_VERIFIED: full exported state matches pre-import backup', flush=True)
        except BaseException as verify_exc:
            print('ROLLBACK_FAILED: ' + str(verify_exc), flush=True)
            raise ImportErrorSafe('Multi-bank import failed; rollback could not be verified') from exc
        raise ImportErrorSafe('Multi-bank import failed; original state restored and verified') from exc


def frame(command, offset=0, data=b''):
    require(command in (BEGIN, END, WRITE_RGB), 'Forbidden write opcode')
    if command in (BEGIN, END):
        require(offset == 0 and not data, 'Configure marker has unexpected payload')
    else:
        require(data and len(data) <= MAX_PAYLOAD and 0 <= offset and
                offset + len(data) <= BANK_COUNT * BANK_BYTES,
                'Invalid RGB write payload or address')
    request = bytearray(REPORT_SIZE)
    request[0], request[3], request[4] = REPORT_ID, command, len(data)
    struct.pack_into('<H', request, 5, offset)
    request[8:8+len(data)] = data
    struct.pack_into('<H', request, 1, sum(request[3:]) & 0xffff)
    return bytes(request)


def one_bank_packets(bank, rgb):
    require(isinstance(bank, int) and 0 <= bank < BANK_COUNT, 'Bank 0..9 required')
    require(len(rgb) == BANK_BYTES, 'RGB bank must be 378 bytes')
    packets = []
    for pos in range(0, BANK_BYTES, MAX_PAYLOAD):
        payload = rgb[pos:pos+MAX_PAYLOAD]
        req = frame(WRITE_RGB, bank*BANK_BYTES+pos, payload)
        require(req[3] == WRITE_RGB and req[4] <= MAX_PAYLOAD and
                bank*BANK_BYTES <= int.from_bytes(req[5:7], 'little') and
                int.from_bytes(req[5:7], 'little') + req[4] <= (bank+1)*BANK_BYTES,
                'Attempted cross-bank RGB write')
        packets.append(req)
    require(len(packets) == 7 and sum(p[4] for p in packets) == BANK_BYTES,
            'Unexpected RGB packet count')
    return packets


def locate_device():
    matches = []
    for entry in sorted(Path('/sys/class/hidraw').glob('hidraw*')):
        try:
            uevent = (entry / 'device/uevent').read_text(encoding='utf-8')
            desc = (entry / 'device/report_descriptor').read_bytes()
            node = Path('/dev') / entry.name
            if DEVICE_UDEV in uevent and VENDOR_DESCRIPTOR in desc and stat.S_ISCHR(node.stat().st_mode):
                matches.append(node)
        except OSError:
            pass
    require(len(matches) == 1, 'Expected exactly one GK650K vendor HID, got %r' % matches)
    return matches[0]


def send(fd, request):
    require(len(request) == REPORT_SIZE and request[3] in (BEGIN, END, WRITE_RGB),
            'Not an allowed write request')
    require(os.write(fd, request) == REPORT_SIZE, 'Short HID output report')
    deadline = time.monotonic() + TIMEOUT
    while time.monotonic() < deadline:
        ready, _, _ = select.select([fd], [], [], max(0.001, deadline - time.monotonic()))
        if not ready:
            continue
        try:
            response = os.read(fd, REPORT_SIZE)
        except BlockingIOError:
            continue
        if len(response) < 8 or response[:7] != request[:7]:
            continue
        require(len(response) == REPORT_SIZE and response[7] == 0,
                'HID configure/write response status or size invalid')
        return
    raise ImportErrorSafe('Timeout on HID write acknowledgement opcode 0x%02X' % request[3])


def write_single_bank(bank, data, send_request):
    requests = one_bank_packets(bank, data)
    started = True
    primary = None
    try:
        send_request(frame(BEGIN))
        for i, req in enumerate(requests):
            print('WRITE_RGB 0x0B bank=%d part=%d/7 offset=0x%04X bytes=%d' %
                  (bank, i+1, int.from_bytes(req[5:7], 'little'), req[4]), flush=True)
            send_request(req)
        time.sleep(0.01)
    except BaseException as exc:
        primary = exc
    try:
        send_request(frame(END))
    except BaseException as exc:
        if primary is None:
            primary = exc
        else:
            print('WARNING: END_CONFIGURE also failed: ' + str(exc), flush=True)
    if primary is not None:
        raise primary


def device_write(bank, data):
    node = locate_device()
    fd = os.open(str(node), os.O_RDWR | os.O_NONBLOCK | getattr(os, 'O_CLOEXEC', 0))
    try:
        write_single_bank(bank, data, lambda req: send(fd, req))
    finally:
        os.close(fd)


def state_directory():
    if os.geteuid() == 0 and os.environ.get('SUDO_USER') not in (None, 'root'):
        return Path(pwd.getpwnam(os.environ['SUDO_USER']).pw_dir) / '.local' / 'state'
    return Path(os.environ.get('XDG_STATE_HOME') or str(Path.home() / '.local' / 'state'))


def lock_keyboard():
    directory = state_directory()
    require(directory.is_dir(), 'User state directory absent; refusing to create it')
    require(not (directory / 'gk650k-omnis-dim.state').exists(),
            'Keyboard is dimmed OFF, activate it before restoring RGB')
    path = directory / 'gk650k-omnis-dim.lock'
    flags = os.O_RDWR | os.O_CREAT | getattr(os, 'O_NOFOLLOW', 0) | getattr(os, 'O_CLOEXEC', 0)
    fd = os.open(str(path), flags, 0o600)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except (BlockingIOError, OSError):
        os.close(fd)
        raise ImportErrorSafe('Another GK650K operation holds the configuration lock')
    return fd


def durable_backup(data, banks):
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    tag = '-'.join(map(str, banks))
    for suffix in range(100):
        path = Path.cwd() / ('gk650-rgb-banks-%s-before-import-%s-%d%s.json' %
                             (tag, stamp, os.getpid(), '-%d' % suffix if suffix else ''))
        try:
            fd = os.open(str(path), os.O_WRONLY | os.O_CREAT | os.O_EXCL |
                         getattr(os, 'O_NOFOLLOW', 0), 0o600)
            break
        except FileExistsError:
            continue
    else:
        raise ImportErrorSafe('Could not allocate unique pre-import backup')
    with os.fdopen(fd, 'wb') as file:
        file.write(data)
        file.flush()
        os.fsync(file.fileno())
    dir_fd = os.open(str(path.parent), os.O_RDONLY | getattr(os, 'O_DIRECTORY', 0))
    try:
        os.fsync(dir_fd)
    finally:
        os.close(dir_fd)
    return path


def on_signal(signum, frame_):
    raise ImportErrorSafe('Interrupted by signal %d' % signum)


def run(args):
    baseline_path = args.baseline
    baseline, _ = verified_snapshot(baseline_path, args.exporter)
    print('BASELINE VERIFIED:', baseline_path.resolve(), flush=True)
    lock_fd = None
    if args.apply:
        lock_fd = lock_keyboard()
    try:
        with tempfile.TemporaryDirectory(prefix='gk650-rgb-multibank-') as dirname:
            directory = Path(dirname)
            def scan(label):
                output = directory / (label + '.json')
                return capture_verified(args.exporter, output)

            print('PRECHECK: two full READ-ONLY scans', flush=True)
            current = scan('precheck')
            problems = differences_except_banks(baseline, current, args.banks)
            for bank in args.banks:
                changed = changed_slots(current['rgb_banks'][bank], baseline['rgb_banks'][bank])
                print('BANK_%d: changed_rgb_slots=%d slots=%s' %
                      (bank, len(changed), ','.join(map(str, changed[:30])) or 'none'), flush=True)
            print('OTHER_REGIONS: ' + (', '.join(problems) if problems else 'IDENTICAL'), flush=True)
            if problems:
                print('RESTORE_ALLOWED: NO; unexpected differences outside selected RGB banks',
                      flush=True)
                return 2
            plan = changed_banks(baseline, current, args.banks)
            if not plan:
                print('RESTORE: NO_OP; all selected banks already match baseline, 0 hardware writes',
                      flush=True)
                return 0
            require(current['configuration'][0] == 0 and current['configuration'][1] == 0x14,
                    'Restore permitted only in active profile 0 with Custom RGB mode (0x14)')
            print('RESTORE_PLAN: requested_banks=%s changed_banks=%s transactions=%d packets=%d bytes=%d' %
                  (','.join(map(str, args.banks)), ','.join(map(str, plan)),
                   len(plan), 7*len(plan), BANK_BYTES*len(plan)), flush=True)
            if not args.apply:
                print('DRY_RUN: READ_ONLY; use --apply only for intentional multi-bank restore',
                      flush=True)
                return 0
            backup_path = durable_backup((directory / 'precheck.json').read_bytes(), plan)
            print('BACKUP:', backup_path, flush=True)
            verified_snapshot(backup_path, args.exporter)
            print('FINAL_PREWRITE_CHECK: two more READ-ONLY scans', flush=True)
            require(compare_all(scan('final-prewrite'), current),
                    'Device changed after durable backup; refusing any write')
            try:
                restore_multiple_banks(plan, baseline, current, scan, device_write)
            except BaseException:
                print('BACKUP_RETAINED:', backup_path, flush=True)
                print('MANUAL_RECOVERY_BACKUP:', backup_path, flush=True)
                raise
            print('BACKUP_RETAINED:', backup_path, flush=True)
            return 0
    finally:
        if lock_fd is not None:
            os.close(lock_fd)


def self_test():
    import contextlib
    import io
    assert parse_banks('0,9,3') == (0, 3, 9)
    assert parse_banks('all') == tuple(range(10))
    for invalid in ('', ',1', '1,', '1,,2', '1,1', '-1', '10', 'foo', '1;2'):
        try:
            parse_banks(invalid)
        except ImportErrorSafe:
            pass
        else:
            raise AssertionError('Invalid bank selector accepted: ' + repr(invalid))
    assert [int.from_bytes(p[5:7], 'little') for p in one_bank_packets(9, bytes(BANK_BYTES))] == [3402, 3458, 3514, 3570, 3626, 3682, 3738]
    assert [p[4] for p in one_bank_packets(0, bytes(BANK_BYTES))] == [56]*6+[42]
    for opcode in (0x03, 0x05, 0x06, 0x07, 0x09, 0x0A, 0x12, 0x13, 0x1B):
        try:
            frame(opcode, 0, b'1')
        except ImportErrorSafe:
            pass
        else:
            raise AssertionError('Forbidden opcode accepted')
    bank = bytes((i*3) % 256 for i in range(BANK_BYTES))
    stream = []
    with contextlib.redirect_stdout(io.StringIO()):
        write_single_bank(8, bank, lambda req: stream.append(req))
    assert [x[3] for x in stream] == [BEGIN]+[WRITE_RGB]*7+[END]
    assert b''.join(req[8:8+req[4]] for req in stream[1:-1]) == bank
    assert all(3024 <= int.from_bytes(x[5:7], 'little') < 3402 for x in stream[1:-1])
    stream = []
    def fail_at_third(req):
        stream.append(req)
        if len(stream) == 4:
            raise ImportErrorSafe('Injected HID failure')
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            write_single_bank(8, bank, fail_at_third)
    except ImportErrorSafe:
        pass
    else:
        raise AssertionError('Simulated transaction failure not detected')
    assert stream[-1][3] == END
    original = dict(capabilities=b'aaaaaaa', configuration=b'\x00\x14' + bytes(191),
                    rgb_banks=[bytes([i])*BANK_BYTES for i in range(10)],
                    key_assignments=b'k'*378, physical_positions=b'p'*126)
    target = expected_after(expected_after(original, 1, b'\xab'*BANK_BYTES), 9, b'\xcd'*BANK_BYTES)
    assert changed_banks(target, original, (0,1,9)) == [1,9]
    assert changed_slots(original['rgb_banks'][1], target['rgb_banks'][1]) == list(range(126))
    assert differences_except_banks(target, original, (1,9)) == []
    assert differences_except_banks(target, original, (9,)) == ['RGB_BANK_1']
    assert differences_except_banks(target, expected_after(original, 2, b'\xff'*BANK_BYTES), (1,9)) == ['RGB_BANK_2']
    unexpected = dict(original)
    unexpected['configuration'] = b'\x01' + original['configuration'][1:]
    assert differences_except_banks(target, unexpected, (1,9)) == ['CONFIGURATION']
    assert not compare_all(original, target) and compare_all(original, original)

    class Mock:
        def __init__(self, fail_bank=None, silent_bank=None):
            self.state = dict(original)
            self.state['rgb_banks'] = list(original['rgb_banks'])
            self.fail_bank = fail_bank
            self.silent_bank = silent_bank
            self.failed_once = False
            self.log = []
        def write(self, bank, rgb):
            self.log.append(bank)
            if self.silent_bank == bank and not self.failed_once:
                self.failed_once = True
                return
            if self.fail_bank == bank and not self.failed_once:
                self.failed_once = True
                self.state['rgb_banks'][bank] = rgb[:56] + self.state['rgb_banks'][bank][56:]
                raise ImportErrorSafe('Simulated partial bank write')
            self.state = expected_after(self.state, bank, rgb)
        def capture(self, _label):
            return dict(self.state, rgb_banks=list(self.state['rgb_banks']))

    mock = Mock()
    with contextlib.redirect_stdout(io.StringIO()):
        restore_multiple_banks([1,9], target, original, mock.capture, mock.write)
    assert compare_all(mock.state, target) and mock.log == [1,9]
    mock = Mock(fail_bank=9)
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            restore_multiple_banks([1,9], target, original, mock.capture, mock.write)
    except ImportErrorSafe as exc:
        assert 'restored and verified' in str(exc)
    else:
        raise AssertionError('Partial-write failure went unnoticed')
    assert compare_all(mock.state, original) and mock.log == [1,9,9,1]
    mock = Mock(silent_bank=1)
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            restore_multiple_banks([1,9], target, original, mock.capture, mock.write)
    except ImportErrorSafe as exc:
        assert 'restored and verified' in str(exc)
    else:
        raise AssertionError('Missing readback went unnoticed')
    assert compare_all(mock.state, original) and mock.log == [1,1]
    print('SELFTEST OK: multi-bank selectors/whitelist, packet offsets, per-bank readback, reverse rollback on partial write, no HID opened')


def main():
    cli = argparse.ArgumentParser(description='GK650K guarded multi-bank RGB restore from verified full export')
    mode = cli.add_mutually_exclusive_group(required=True)
    mode.add_argument('--self-test', action='store_true')
    mode.add_argument('--preview', action='store_true')
    mode.add_argument('--dry-run', action='store_true')
    mode.add_argument('--apply', action='store_true')
    cli.add_argument('--banks', help='Explicit bank list such as 2,8,9 or all')
    cli.add_argument('--baseline', type=Path)
    cli.add_argument('--exporter', type=Path, default=DEFAULT_EXPORTER)
    args = cli.parse_args()
    if args.self_test:
        self_test()
        return 0
    if args.preview:
        print('PREVIEW: no HID access and no files created')
        print('--banks 1,9 or --banks all; only changed selected banks are written')
        print('Only --apply can write: 0x01 BEGIN, 0x0B RGB, 0x02 END; 7 packets per changed bank')
        print('Each bank has its own configure transaction and 190-read full postcheck')
        print('Read-only precheck and final-prewrite recheck; non-selected regions must match baseline')
        print('Reverse-order rollback of all attempted banks is best-effort only')
        print('Profiles, keymaps, physical positions, firmware, macros are never written')
        return 0
    if args.banks is None or args.baseline is None:
        cli.error('--dry-run/--apply require --banks 0,3,9 (or all) and --baseline SNAPSHOT.json')
    args.banks = parse_banks(args.banks)
    return run(args)


if __name__ == '__main__':
    try:
        signal.signal(signal.SIGINT, on_signal)
        signal.signal(signal.SIGTERM, on_signal)
        sys.exit(main())
    except (ImportErrorSafe, ValueError, OSError, KeyError, TypeError,
            IndexError, json.JSONDecodeError, subprocess.TimeoutExpired) as exc:
        print('ERROR:', exc, file=sys.stderr, flush=True)
        sys.exit(1)
PY
