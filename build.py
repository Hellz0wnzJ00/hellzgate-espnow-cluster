"""Build a role with the exact framework revision; never flashes hardware."""
import argparse,os,subprocess,sys
from pathlib import Path
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('role',choices=['master','node']);parser.add_argument('--dry-run',action='store_true')
root=Path(__file__).resolve().parent
source=root/'source/firmware'
profiles=['usb']
if (source/'sdkconfig.fullgate-master').is_file():
    profiles.append('fullgate')
parser.add_argument('--profile', choices=profiles, default='usb')
parser.add_argument('--build-dir', type=Path, help='Use a separate build directory')
parser.add_argument('--configure-only',action='store_true',help='Resolve SDK configuration without producing an image')
args=parser.parse_args()
if args.profile=='fullgate' and args.role!='master':
    parser.error('FullGate peripherals belong to the master only')
idf=Path(os.environ.get('IDF_PATH',''))
if not (idf/'tools/idf.py').is_file():parser.error('Activate the ESP-IDF 5.5.3 environment first.')
revision=subprocess.check_output(['git','-C',str(idf),'rev-parse','HEAD'],text=True).strip()
if revision!='2c211b236707889e8400c4dc5644dd5c4ee071e0':parser.error('Use the exact ESP-IDF commit in BUILDING.md.')
build=args.build_dir.resolve() if args.build_dir else root/'builds'/args.profile/args.role
defaults=[source/n for n in ('sdkconfig.defaults','sdkconfig.xiao','sdkconfig.beta-common','sdkconfig.beta-'+args.role)]
if args.profile=='fullgate':
    defaults.extend([source/'sdkconfig.fullgate', source/'sdkconfig.fullgate-master'])
command=[sys.executable,str(idf/'tools/idf.py'),'-C',str(source),'-B',str(build),'-D','HG_BETA_ROLE='+args.role,'-D','SDKCONFIG='+str(build/'sdkconfig'),'-D','SDKCONFIG_DEFAULTS='+';'.join(str(p) for p in defaults),'reconfigure' if args.configure_only else 'build']
if args.dry_run:print(subprocess.list2cmdline(command))
else:subprocess.run(command,check=True)
