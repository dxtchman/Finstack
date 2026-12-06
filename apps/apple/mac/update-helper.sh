#!/bin/sh
# Firefin for the Mac putting a new version of itself in place. The app runs this as it quits (Updates.swift), and
# CI runs it on the app it built:
#   $1  the running app's process id
#   $2  its bundle (/Applications/Firefin.app)
#   $3  the new bundle, unpacked from the release's zip and checked
# It waits for the app to be gone (half a minute at most), moves the old bundle aside, moves the new one into its
# place, removes the old one and opens the new one. If the new one won't move in, the old one is put back.
pid="$1"
app="$2"
new="$3"
[ -n "$pid" ] && [ -d "$app" ] && [ -d "$new" ] || exit 1
old="$app.old-$$"
n=0
while kill -0 "$pid" 2>/dev/null && [ $n -lt 150 ]; do
    sleep 0.2
    n=$((n + 1))
done
if mv "$app" "$old"; then
    if mv "$new" "$app"; then
        rm -rf "$old"
    else
        mv "$old" "$app"
    fi
fi
# The folder the new bundle was unpacked in, now empty.
case "$(dirname "$new")" in
    */unpacked) rm -rf "$(dirname "$new")" ;;
esac
# FIREFIN_OPEN: what opens the app, for CI's check of this script (which only wants to see it asked for).
${FIREFIN_OPEN:-open} "$app"
