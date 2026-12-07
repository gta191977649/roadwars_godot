"""Silently profile real Enhanced solar rendering at 2560x1440 with five AI."""
import argparse
import json
from pathlib import Path
import re
import subprocess
from local_config import ROOT, load_config, game_directory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--project-dir', type=Path, default=ROOT / 'platform/godot/project')
    parser.add_argument('--label', required=True)
    parser.add_argument('--driver', choices=['vulkan','opengl3'], default='vulkan')
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9_-]+',args.label): parser.error('Use a simple label')
    output = ROOT / ('build/sun_profile_'+args.label+'.json')
    command = [load_config()['godot_executable'],'--audio-driver','Dummy','--fixed-fps','120',
               '--rendering-driver',args.driver,'--rendering-method',
               'gl_compatibility' if args.driver=='opengl3' else 'forward_plus',
               '--path',str(args.project_dir.resolve()),'--script','res://race_sun_profile.gd','--',
               '--race','--race-track=Badlands','--race-vehicle=Animal','--race-ai=5','--race-seed=31',
               '--no-debug-overlay','--game-dir='+str(game_directory()),'--sun-output='+str(output)]
    result = subprocess.run(command,cwd=ROOT,capture_output=True,text=True,timeout=120)
    text = result.stdout+result.stderr
    output.with_suffix('.log').write_text(text,encoding='utf-8')
    print(text)
    if result.returncode or 'ROADWARS_SUN_PROFILE_OK' not in text or 'ERROR:' in text: return 1
    data=json.loads(output.read_text())
    if data['open']['luminance']-data['blocked']['luminance'] < .3:
        raise AssertionError('Native sun disk/occlusion regressed')
    return 0


if __name__=='__main__': raise SystemExit(main())
