"""Turn the two isolated firmware traces into paired, content-free measurements.

Use a diagnostic build on the RAM fixture. After importing a text long enough
for 43 turns, run A (10 MHz full area) then g (optimized display path).
The input is a serial text log. The output contains numbers only, never titles.
"""
from pathlib import Path
from statistics import median
import csv
import re
import sys

VIEW = re.compile(r'view 1 \| draw (\d+) us \| (full|partial) (\d+) ms \| ESP_OK \| delta (\d+) \| cycle (\d+)')
AREA = re.compile(r'area (\d+) B \| drive (\d+) ms \| sync (\d+) ms')
FIELDS = 'turn draw_us type panel_ms changed partials standby area_bytes drive_ms sync_ms'.split()


def parse(block):
    before, after = block.split('bench done', 1)
    rows = []
    standby = 0
    for line in (before + '\n' + after.split('view 0 |', 1)[0]).splitlines():
        if 'standby ESP_OK' in line:
            standby = 1
        match = VIEW.search(line)
        if match:
            draw, kind, panel, changed, cycle = match.groups()
            rows.append([len(rows), int(draw), kind, int(panel), int(changed), int(cycle), standby])
            standby = 0
        match = AREA.search(line)
        if match:
            rows[-1].extend(map(int, match.groups()))
    assert len(rows) == 46 and all(len(r) == len(FIELDS) for r in rows)
    assert rows[0][2] == 'full' and sum(r[6] for r in rows) == 9
    assert [r[0] for r in rows[1:] if r[2] == 'full'] == [20, 40]
    return rows[1:44], rows[44:]


def summarize(label, rows):
    total = [r[1] / 1000 + r[3] for r in rows]
    p95 = sorted(total)[(95 * len(rows) - 1) // 100]
    print(f'{label} ({len(rows)}) draw {median(r[1] for r in rows)} us, '
          f'driver {median(r[3] for r in rows)} ms, combined {median(total):.3f} ms, '
          f'p95 {p95:.3f} ms, area {median(r[7] for r in rows)} bytes')


def main():
    text = Path(sys.argv[1]).read_text()
    baseline, optimized = text.split('bench start baseline', 1)[1].split('bench start optimized', 1)
    original, marks_before = parse(baseline)
    tuned, marks_after = parse(optimized)
    for a, b in zip(original + marks_before, tuned + marks_after):
        assert a[2] == b[2] and a[4:7] == b[4:7] and a[7] == 48000
    for label, rows, marks in [('baseline', original, marks_before), ('optimized', tuned, marks_after)]:
        partial = [r for r in rows if r[2] == 'partial']
        summarize(label, partial)
        summarize('warm', [r for r in partial if not r[6]])
        summarize('standby', [r for r in partial if r[6]])
        summarize('bookmark', marks)
    if len(sys.argv) > 2:
        with Path(sys.argv[2]).open('w', newline='') as output:
            writer = csv.writer(output, lineterminator='\n')
            writer.writerow(FIELDS + ['baseline_' + FIELDS[i] for i in (1, 3, 7, 8, 9)])
            for new, old in zip(tuned, original):
                writer.writerow(new + [old[i] for i in (1, 3, 7, 8, 9)])


if __name__ == '__main__':
    main()
