#!/usr/bin/env bash
set -euo pipefail
host="${TELE_IOS_MAC:?set TELE_IOS_MAC to user@host of the mac}"
root="$(cd "$(dirname "$0")/../../.." && pwd)"
rsync -rlpzc --delete --exclude=.git --exclude=/out "$root/" "$host:tele-ios/tdesktop/"
