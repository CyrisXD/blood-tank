#!/bin/bash
# Copy the home screen app to the console over ftpsrv (port 2121): ./deploy.sh <ps5-ip>
set -e; cd "$(dirname "$0")/dist"; : "${1:?usage: ./deploy.sh <ps5-ip>}"
for f in sce_sys/icon0.png sce_sys/param.json sce_module/libc.prx; do
  curl -sS --fail --connect-timeout 5 --ftp-create-dirs -T "PPSA96666/$f" "ftp://$1:2121/data/homebrew/PPSA96666/$f"; echo "sent $f"
done
# Swap the program in by rename, so a copy that is still running keeps its own file.
D=/data/homebrew/PPSA96666
curl -sS --fail --connect-timeout 5 -T PPSA96666/eboot.bin "ftp://$1:2121$D/eboot.new" -Q "-RNFR $D/eboot.new" -Q "-RNTO $D/eboot.bin"; echo "sent eboot.bin"
echo "ShadowMount+ should now add Blood Tank to the home screen."
