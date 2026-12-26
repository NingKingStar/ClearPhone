"""Read replay.py --bench PDH JSON + PresentMon 2.6.1 --v1_metrics CSV."""
import csv
import json
import sys
from pathlib import Path
from statistics import mean
from PIL import Image, ImageChops, ImageStat

build = Path(__file__).resolve().parents[1] / 'build'
print('player,phase,cpu,3D,Copy,VideoDecode,MiB,submitted,displayed,dropped,display_fps,'
      'p95_present_ms,p95_display_ms,mean_present_api_ms,mean_to_display_ms,local_ms')


def percentile(values):
    return round(sorted(values)[int((len(values)-1)*.95)], 3) if values else '-'


for mode in ['auto', 'disabled']:
    for index in range(2):
        images = []
        for player in ['stable', 'native']:
            stem = build / f'{player}-{mode}-{index}'
            results = json.loads(stem.with_suffix('.json').read_text())
            images.append(Image.open(stem.with_suffix('.png')))
            with stem.with_suffix('.csv').open() as stream:
                rows = list(csv.DictReader(stream))
            for phase in ['dynamic', 'static', 'scaled', 'hidden', 'restored']:
                sample = results[phase]
                start, end = sample['begin'], sample['end']
                # PresentMon 2.6.1 v1 outputs QPCTime in seconds with --qpc_time_ms.
                submits = [x for x in rows if start <= float(x['QPCTime'])*1000 < end]
                shown = [x for x in submits if x['Dropped'] == '0']
                if phase in ('dynamic', 'scaled', 'restored') and not submits:
                    raise ValueError(f'{stem} {phase}: no trace')
                if player == 'native' and phase in ('static', 'hidden'):
                    assert not any(start+100 < float(x['QPCTime'])*1000 < end-100 for x in submits), (
                        f'{stem} {phase}: unexpected present')
                present = [float(x['msBetweenPresents']) for x in submits[1:]]
                display = [float(x['msBetweenDisplayChange']) for x in shown[1:]]
                gpu = [round(sample.get(k, 0), 3) for k in ('cpu','3D','Copy','VideoDecode','MiB')]
                print(stem.name, phase, *gpu, len(submits), len(shown), len(submits)-len(shown),
                      round(len(shown)*1000/(end-start), 2), percentile(present), percentile(display),
                      round(mean(float(x['msInPresentAPI']) for x in submits), 3) if submits else '-',
                      round(mean(float(x['msUntilDisplayed']) for x in shown), 3) if shown else '-',
                      results['local_ms'], sep=',')
        difference = ImageChops.difference(*images)
        assert mean(ImageStat.Stat(difference).mean) < 1, 'visible RGB difference'
        print('#', mode, index, 'mean absolute RGB error', mean(ImageStat.Stat(difference).mean),
              'max', max(pair[1] for pair in difference.getextrema()), file=sys.stderr)
