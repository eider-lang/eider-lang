#!/bin/sh
# Prints a GitHub token of an App for the repositories of the organization that it is installed on: contents only, for an hour.
#   sh scripts/app-token.sh <App ID> <file with the App's private key> <organization>
# A job's own token can write to its own repository only; tagging the libraries and adding to the registry needs this one (publish.yml).
set -e
api=https://api.github.com
b64() { openssl base64 -A | tr '+/' '-_' | tr -d '='; }
now=$(date +%s)
claims=$(printf '{"alg":"RS256","typ":"JWT"}' | b64).$(printf '{"iat":%s,"exp":%s,"iss":"%s"}' $((now - 60)) $((now + 540)) "$1" | b64)
jwt=$claims.$(printf %s "$claims" | openssl dgst -sha256 -sign "$2" -binary | b64)
# (the header goes through stdin: arguments can be seen by other processes)
call() { printf 'Authorization: Bearer %s\n' "$jwt" | curl -fsS --retry 3 -H @- -H 'Accept: application/vnd.github+json' "$@"; }
id=$(call "$api/orgs/$3/installation" | python3 -I -c 'import json,sys; print(json.load(sys.stdin)["id"])')
call -X POST -d '{"permissions":{"contents":"write"}}' "$api/app/installations/$id/access_tokens" | python3 -I -c 'import json,sys; print(json.load(sys.stdin)["token"])'
