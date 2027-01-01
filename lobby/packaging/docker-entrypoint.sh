#!/bin/sh
# The container's start: the server never runs as root. It runs as the owner of the /data folder it was given (on Unraid: nobody), and a folder
# that Docker made itself, which belongs to root, is given to the user "lobby" first. With docker run --user it starts as that user.
set -e
if [ "$(id -u)" = 0 ]; then
    u=$(stat -c %u /data) g=$(stat -c %g /data)
    if [ "$u" = 0 ]; then u=$(id -u lobby) g=$(id -g lobby); chown -R "$u:$g" /data; fi
    exec setpriv --reuid="$u" --regid="$g" --clear-groups /usr/local/bin/cvs2_lobby --data /data "$@"
fi
exec /usr/local/bin/cvs2_lobby --data /data "$@"
