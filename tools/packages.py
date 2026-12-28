#!/usr/bin/env python3
"""Build signed Vellum packages and publish them to the repository on the tablet."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from common import ROOT, SSH_OPTIONS, check_elf, check_host, run

DEPLOY = ROOT / 'client/tablet/deploy'
REPOSITORY = ROOT / 'dist/packages/aarch64'
KEY = Path.home() / '.config/ink/ink.rsa'
IMAGE = 'alpine:3.23'
REMOTE = '/home/root/.vellum/ink-repo'
OS_RANGE = 'remarkable-os>=3.29.1 remarkable-os<3.29.2'
# Package name -> title in AppLoad, description, launcher installed beside the binary and its arguments.
PACKAGES = {
    'knowledge': ('Knowledge', 'Obsidian-backed knowledge base', 'run-on-tablet.sh', ['evdevtablet', 'infinity']),
    'theatre-host': ('Theatre', 'Opens Theatre development builds', 'run-theatre-host.sh', []),
}


def apk(mounts, script, *args):
    volumes = [part for source, target in mounts for part in ('-v', f'{source}:{target}')]
    run('docker', 'run', '--rm', *volumes, IMAGE, 'sh', '-euc', script, 'sh', *args)


def appload_entry(name, title, launcher, arguments):
    """Launches from a separate unit, since the launcher stops Xochitl and AppLoad with it."""
    return {
        'name': title,
        'application': '/usr/bin/systemd-run',
        'args': ['--collect', f'--unit={name}-launch', f'/home/root/{name}/current/{launcher}', *arguments],
        'disablesWindowedMode': True,
    }


def create_key():
    if KEY.exists():
        return
    KEY.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    run('openssl', 'genrsa', '-out', KEY, '4096', stderr=subprocess.DEVNULL)
    KEY.chmod(0o600)
    run('openssl', 'rsa', '-in', KEY, '-pubout', '-out', f'{KEY}.pub', stderr=subprocess.DEVNULL)


def build(name, version, binary, commit):
    check_elf(binary)
    create_key()
    REPOSITORY.mkdir(parents=True, exist_ok=True)
    title, description, launcher, arguments = PACKAGES[name]
    with tempfile.TemporaryDirectory(dir=ROOT / 'dist') as stage:
        os.mkdir(f'{stage}/bin')
        shutil.copy2(binary, f'{stage}/bin/{name}')
        shutil.copy2(DEPLOY / launcher, f'{stage}/bin/{launcher}')
        Path(stage, 'external.manifest.json').write_text(
            json.dumps(appload_entry(name, title, launcher, arguments), indent=2))
        # /home/root keeps its private mode on the tablet.
        apk([(stage, '/stage:ro'), (REPOSITORY, '/repository'), (KEY, '/ink.rsa:ro')], '''
folder=/root-files/home/root/$1/current
entry=/root-files/home/root/xovi/exthome/appload/$1
mkdir -p "$folder" "$entry"
cp /stage/bin/* "$folder/"
cp /stage/external.manifest.json "$entry/"
chown -R 0:0 /root-files
chmod 755 "$folder"/*
chmod 700 /root-files/home/root
apk mkpkg --compat 3.0.0 --files /root-files --sign-key /ink.rsa --output "/repository/$1-$2.apk" \\
    --info "name:$1" --info "version:$2" --info arch:aarch64 --info "description:$3" \\
    --info "depends:$4" --info "repo-commit:$5" --info license:custom --info url:https://github.com/betterink
''', name, version, description, f'rmpp {OS_RANGE}', commit)
    index()
    print(f'Built {REPOSITORY / f"{name}-{version}.apk"}')


def index():
    apk([(REPOSITORY, '/repository'), (KEY, '/ink.rsa:ro'), (f'{KEY}.pub', '/etc/apk/keys/ink.rsa.pub:ro')], '''
cd /repository
apk mkndx --sign-key /ink.rsa --description ink --output APKINDEX.tar.gz ./*.apk
''')


def publish(host):
    """Copies the repository and registers it after Vellum's own."""
    with tempfile.TemporaryDirectory() as folder:
        shutil.copytree(REPOSITORY, f'{folder}/aarch64')
        shutil.copy2(f'{KEY}.pub', f'{folder}/ink.rsa.pub')
        archive = subprocess.run(['tar', '--no-xattrs', '--no-mac-metadata', '-cf', '-', '-C', folder, '.'],
                                 check=True, capture_output=True,
                                 env=os.environ | {'COPYFILE_DISABLE': '1'}).stdout
    run('ssh', *SSH_OPTIONS, host, f'''set -eu
apk=/home/root/.vellum/etc/apk
rm -rf {REMOTE}.new && mkdir -p {REMOTE}.new
tar -xf - -C {REMOTE}.new
chown -R 0:0 {REMOTE}.new
mv {REMOTE}.new/ink.rsa.pub "$apk/keys/ink.rsa.pub"
rm -rf {REMOTE} && mv {REMOTE}.new {REMOTE}
grep -qx {REMOTE} "$apk/repositories" || echo {REMOTE} >> "$apk/repositories"
/home/root/.vellum/bin/vellum update
''', input=archive)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    build_parser = commands.add_parser('build', help='Package and sign an SDK-built executable')
    build_parser.add_argument('name', choices=PACKAGES)
    build_parser.add_argument('version', help='Package version, such as 0.1.0-r0')
    build_parser.add_argument('--binary', type=Path, required=True)
    build_parser.add_argument('--commit', required=True, help='Source commit of the executable')
    publish_parser = commands.add_parser('publish', help='Copy the repository to the tablet')
    publish_parser.add_argument('--host', default='rm')
    args = parser.parse_args()
    if args.command == 'build':
        build(args.name, args.version, args.binary, args.commit)
    else:
        check_host(args.host)
        publish(args.host)


if __name__ == '__main__':
    try:
        main()
    except subprocess.CalledProcessError as error:
        print(f'Error: {Path(str(error.cmd[0])).name} failed (exit {error.returncode}).', file=sys.stderr)
        sys.exit(1)
    except (RuntimeError, OSError) as error:
        print(f'Error: {error}', file=sys.stderr)
        sys.exit(1)
