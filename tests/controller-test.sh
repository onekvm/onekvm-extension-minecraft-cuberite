#!/bin/sh
set -eu

binary=$1
"$binary" --health

enable='{"api_version":1,"event":"enable","extension_id":"minecraft-cuberite","revision":1,"enabled":true,"settings":{"service_enabled":true,"listen_port":25565,"max_players":2,"view_distance":4,"authenticate":false},"reason":"enable"}'
enable_output=$(printf '%s' "$enable" | "$binary" --controller)
case "$enable_output" in
    *'"type":"ensure"'*'"name":"server"'*) ;;
    *) echo "enable plan did not ensure server: $enable_output" >&2; exit 1 ;;
esac

change='{"api_version":1,"event":"config_changed","extension_id":"minecraft-cuberite","revision":2,"enabled":true,"settings":{"service_enabled":true,"listen_port":25566,"max_players":1,"view_distance":3,"authenticate":false},"reason":"configure","changed_keys":["listen_port"]}'
change_output=$(printf '%s' "$change" | "$binary" --controller)
case "$change_output" in
    *'"type":"remove"'*'"type":"ensure"'*) ;;
    *) echo "config change plan did not replace server: $change_output" >&2; exit 1 ;;
esac

stop='{"api_version":1,"event":"config_changed","extension_id":"minecraft-cuberite","revision":3,"enabled":true,"settings":{"service_enabled":false,"listen_port":25565,"max_players":2,"view_distance":4,"authenticate":false},"reason":"configure","changed_keys":["service_enabled"]}'
stop_output=$(printf '%s' "$stop" | "$binary" --controller)
case "$stop_output" in
    *'"type":"remove_all"'*) ;;
    *) echo "disabled service plan did not remove all workers: $stop_output" >&2; exit 1 ;;
esac

disable='{"api_version":1,"event":"disable","extension_id":"minecraft-cuberite","revision":4,"enabled":false,"settings":{"service_enabled":true,"listen_port":25565,"max_players":2,"view_distance":4,"authenticate":false},"reason":"disable"}'
disable_output=$(printf '%s' "$disable" | "$binary" --controller)
case "$disable_output" in
    *'"type":"remove_all"'*) ;;
    *) echo "disable plan did not remove all workers: $disable_output" >&2; exit 1 ;;
esac

invoke='{"api_version":1,"event":"invoke","extension_id":"minecraft-cuberite","revision":4,"enabled":true,"settings":{"service_enabled":true,"listen_port":25565,"max_players":2,"view_distance":4,"authenticate":false},"reason":"invoke","method":"status","request":{}}'
invoke_output=$(printf '%s' "$invoke" | "$binary" --controller)
case "$invoke_output" in
    *'"listen_port":25565'*'"max_players":2'*) ;;
    *) echo "status response is invalid: $invoke_output" >&2; exit 1 ;;
esac
