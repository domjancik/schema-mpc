"""Open an existing project using the MPC's native launcher over SSH."""

import argparse
from html import escape
from pathlib import Path, PurePosixPath
import re
import shlex
import subprocess
import sys


LOAD = r"""
set -eu
project=$1
quoted=$2
expected=$3
action=$4
test -s "$project" || { echo "Project missing or empty" >&2; exit 2; }
test -x /usr/bin/az01-launch-MPC || { echo "Stock MPC launcher missing" >&2; exit 3; }
systemctl is-active --quiet acvs || { echo "MPC app is not running" >&2; exit 3; }
if [ "$action" = check ]; then printf 'Ready: %s\n' "$project"; exit 0; fi
state=/data/Settings/MPC/CurrentProject
before=$(stat -c '%Y' "$state" 2>/dev/null || echo 0)
directory=/run/systemd/system/acvs.service.d
override="$directory/90-mpc-native-project.conf"
mkdir -p "$directory"
( set -C; printf '[Service]\nExecStart=\nExecStart=/usr/bin/az01-launch-MPC --project "%s"\n' "$quoted" > "$override" ) ||
    { echo "A project launch override already exists" >&2; exit 4; }
cleanup() { rm -f "$override"; systemctl daemon-reload; }
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
systemctl daemon-reload
systemctl restart acvs
step=0
while [ "$step" -lt 45 ]; do
    modified=$(stat -c '%Y' "$state" 2>/dev/null || echo 0)
    if [ "$modified" -gt "$before" ] && grep -Fq -- "$expected" "$state"; then
        printf 'Loaded: %s\n' "$project"
        exit 0
    fi
    step=$((step + 1))
    sleep 1
done
echo "MPC restarted, but did not confirm the requested project" >&2
exit 5
"""


def project_arguments(path):
    if (not path.startswith("/") or PurePosixPath(path).suffix.lower() != ".xpj"
            or ".." in PurePosixPath(path).parts or any(ord(char) < 32 or ord(char) == 127 for char in path)):
        raise ValueError("Provide an absolute MPC path to an existing .xpj file")
    systemd = path.replace("\\", "\\\\").replace('"', '\\"').replace("%", "%%").replace("$", "$$")
    xml = escape(path, quote=True).replace("&#x27;", "&apos;")
    return path, systemd, f'name="lastProjectPath" val="{xml}"'


def endpoint(value):
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.:-]*", value):
        raise ValueError("Specify a hostname or IP address")
    return value


def native_load(host, project, known_hosts=None, host_key_alias=None, check=False):
    host = endpoint(host)
    ssh = ["ssh", "-T", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
           "-o", "ConnectTimeout=4", "-o", "ServerAliveInterval=4", "-o", "ServerAliveCountMax=2"]
    if known_hosts is not None:
        ssh += ["-o", f"UserKnownHostsFile={known_hosts}"]
    if host_key_alias is not None:
        ssh += ["-o", f"HostKeyAlias={endpoint(host_key_alias)}"]
    remote = shlex.join(["sh", "-s", "--", *project_arguments(project), "check" if check else "load"])
    subprocess.run([*ssh, f"root@{host}", remote], input=LOAD.encode("utf-8"), timeout=125, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", required=True, help="MPC hostname or IP")
    parser.add_argument("--known-hosts", type=Path, help="pinned OpenSSH known-hosts file")
    parser.add_argument("--host-key-alias", help="existing pinned identity when the MPC's address changes")
    parser.add_argument("project", help="absolute project path on the MPC")
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--check", action="store_true", help="check the file and launcher without restarting")
    action.add_argument("--restart", action="store_true", help="restart the MPC app and open the saved project")
    args = parser.parse_args()
    try:
        native_load(args.host, args.project, args.known_hosts, args.host_key_alias, args.check)
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
