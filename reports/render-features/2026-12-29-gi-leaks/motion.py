"""Write paired room scripts for the existing rooms.py package."""
from pathlib import Path


def generate(mode):
    lines = ['deterministic on', 'seed 73013', 'overlay off', 'ui off', 'view hide animated morph pfx',
             'set time 22 0']
    if mode == 'pt':
        lines.insert(5, 'toggle pathtrace')
    for i, room in enumerate(('wall', 'thin', 'door', 'floor')):
        x = i * 800
        if room == 'floor':
            lit = '2400 500 -180 2555 320 155'
            start = '2400 115 -170 2555 305 150'
            points = ['2440 125 -160 2577 305 150', '2480 135 -150 2599 305 150']
        else:
            lit = f'{x} 145 242 {x+122} 205 23'
            start = f'{x} 145 -239 {x+122} 205 0'
            points = [f'{x+40} 148 -226 {x+152} 213 0', f'{x+80} 152 -213 {x+182} 222 0']
        lines += [f'cam at {lit}', 'wait 7000', f'shot {room}-lit1', 'wait 5000',
                  f'shot {room}-lit2', 'wait 1', f'cam at {start}']
        for state in ('on', 'move', 'off'):
            for repeat in (1, 2):
                lines.append('wait 10500')
                for pose, point in zip('ab', points):
                    # End the segment on the capture frame. PT needs a stationary accumulation.
                    lines += [f'cam fly {point} 225', 'wait 225' if mode == 'gi' else 'wait 5500',
                              f'shot {room}-{state}{pose}{repeat}', 'wait 1']
                lines.append(f'cam fly {start} 800')
    lines.append('wait 500')
    Path(f'motion-{mode}.bench').write_text('\n'.join(lines)+'\n')


if __name__ == '__main__':
    for mode in ('gi', 'pt'):
        generate(mode)
