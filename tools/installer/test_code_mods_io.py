"""The game's metadata reader (runtime/tools/code_mods_io_test.cpp) polls in a tight loop while setup's
atomic publisher replaces the file 500 times (issue #282). Every publish and every read must succeed.
Synthetic temporary data only."""
from pathlib import Path
import subprocess
import sys
import tempfile
import threading

import code_mods

PUBLISHES = 500


def main():
    with tempfile.TemporaryDirectory(prefix='wwhd-status-') as scratch:
        path = Path(scratch) / 'status, progress.json'
        value = {'stage': 'building', 'payload': 'x' * (512 * 1024), 'done': -1}
        code_mods.atomic_json(path, value)
        reader = subprocess.Popen([sys.argv[1], str(path)], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True)
        errors, published = [], 0
        try:
            if reader.stdout.readline().strip() == 'ready':
                for i in range(PUBLISHES):
                    code_mods.atomic_json(path, dict(value, done=i))
                    published += 1
                    if reader.poll() is not None:
                        break  # the reader failed: stop publishing, report it below
        except BaseException as error:
            errors.append(error)
        finally:
            # A reader that already exited (its own message, an assertion, is above) closed the pipe.
            for action in (lambda: reader.stdin.write('stop\n'), reader.stdin.flush, reader.stdin.close):
                try:
                    action()
                except OSError:
                    pass
            reads = reader.stdout.read().strip()
            reader.stdout.close()
            code = reader.wait(timeout=30)
        if code != 0:
            raise SystemExit('the game-side reader failed (exit status %d) after %d publishes; '
                             'its message is above' % (code, published))
        assert not errors, errors
        assert reads.isdigit() and int(reads) > 0, reads
        print('%d publishes, %d concurrent reads' % (PUBLISHES, int(reads)))


if __name__ == '__main__':
    main()
