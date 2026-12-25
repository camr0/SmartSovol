#!/bin/sh
# Link the SmartSovol component into Moonraker. Safe to run again.
#   ./install.sh                          # Moonraker in ~/moonraker
#   MOONRAKER_PATH=/path/to/moonraker ./install.sh
set -eu

src=$(cd "$(dirname "$0")" && pwd)
repo=$(dirname "$src")
moonraker=${MOONRAKER_PATH:-$HOME/moonraker}
link=$moonraker/moonraker/components/smartsovol.py

if [ ! -d "$moonraker/moonraker/components" ]; then
    echo "error: no Moonraker at $moonraker (set MOONRAKER_PATH)" >&2
    exit 1
fi
if [ -e "$link" ] && [ ! -L "$link" ]; then
    echo "error: $link exists and is not a link, not touching it" >&2
    exit 1
fi
ln -sfn "$src/smartsovol.py" "$link"

# Hide the link from git so Moonraker's update manager does not report an
# untracked file in its checkout.
if exclude=$(git -C "$moonraker" rev-parse --git-path info/exclude 2>/dev/null); then
    case $exclude in /*) ;; *) exclude=$moonraker/$exclude ;; esac
    mkdir -p "$(dirname "$exclude")"
    grep -qxF moonraker/components/smartsovol.py "$exclude" 2>/dev/null ||
        echo moonraker/components/smartsovol.py >>"$exclude"
fi

echo "Linked $link"

# klipper/moonraker-smartsovol.conf enables updates from Mainsail for a clone
# at ~/SmartSovol.
if [ "$repo" != "$HOME/SmartSovol" ]; then
    echo "This clone is at $repo, not ~/SmartSovol: in moonraker-smartsovol.conf,"
    echo "set the [update_manager smartsovol] path to $repo."
fi
