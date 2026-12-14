#!/usr/bin/env sh
# Demo con curl (Linux/macOS/Git Bash). Servicio en http://127.0.0.1:8080
B=${BASE:-http://127.0.0.1:8080}
post() { curl -s -X POST "$B/jobs" -H 'Content-Type: application/json' -d "$1"; echo; }
post '{"type":"sleep","payload":{"ms":3000},"priority":2}'
post '{"type":"hash_file","payload":{"text":"hola"},"priority":5}'
post '{"type":"flaky","payload":{"fail_times":2},"priority":4}'
curl -s "$B/jobs?limit=5"; echo
curl -s "$B/stats"; echo
