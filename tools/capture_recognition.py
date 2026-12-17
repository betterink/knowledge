"""Freeze desktop ink groups as one recognition request."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import struct
import tempfile

from common import ROOT, run

CANVAS = ROOT / 'build/tablet-mac/app/tests/page-screen-test'


def render(folder, strokes):
    (folder / 'draw.json').write_text(json.dumps(strokes, allow_nan=False))
    run(CANVAS, '--capture', folder, env={**os.environ, 'QT_QPA_PLATFORM': 'offscreen',
                                        'QT_QUICK_BACKEND': 'software', 'QT_SCALE_FACTOR': '1'})
    return json.loads((folder / 'strokes.json').read_text())


def image(data):
    return {'pngBase64': base64.b64encode(data).decode('ascii')}


def capture(case, paths):
    note = (case / 'note.txt').read_bytes()
    groups = [json.loads(path.read_text()) for path in paths]
    if any(not group for group in groups):
        raise ValueError('Each path file must contain strokes')
    strokes = [stroke for group in groups for stroke in group]
    times = [point[2] for stroke in strokes for point in stroke]
    if times and (times[0] != 0 or times != sorted(times)):
        raise ValueError('Use one increasing clock starting at zero across all groups')
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        (folder / 'note.txt').write_bytes(note)
        captured = render(folder, strokes)
        candidates = json.loads((folder / 'candidates.json').read_text())
        preview = (folder / 'preview.png').read_bytes()
        if not groups:
            print(json.dumps(candidates, indent=2))
            (case / 'layout.png').write_bytes((folder / 'page.png').read_bytes())
            return

        page = (folder / 'page.png').read_bytes()
        width, height = struct.unpack('>II', page[16:24])
        region = dict(x=0, y=0, width=width, height=height)
        actions = []
        offset = 0
        for index, group in enumerate(groups, 1):
            if len(groups) > 1:
                render(folder, group)
            frame = dict(region=region, pixelsPerUnit=1, pageCrop=image(page),
                         inkCrop=image((folder / 'ink.png').read_bytes()))
            actions.append(dict(kind='ink_group', groupId=f'g{index}', revision=0,
                                candidates=candidates, strokes=captured[offset:offset + len(group)], capture=frame))
            offset += len(group)
        request = dict(requestId=case.name, notePath='Notes/My Page.md', baseSourceHash=hashlib.sha256(note).hexdigest(),
                       actions=actions)
        (case / 'preview.png').write_bytes(preview)
        (case / 'request.json').write_text(json.dumps(request, separators=(',', ':')) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('case', type=Path, help='Directory containing note.txt')
    parser.add_argument('paths', nargs='*', type=Path, help='One JSON stroke array per group, in drawing order')
    args = parser.parse_args()
    capture(args.case.resolve(), args.paths)
