# Health

Health lets a client or supervisor confirm the service is up before using it.

## Sub-features

1. `health-ok` returns `200` with JSON fields `status` and `instance_id`.

## How to get to it (user POV)

1. `GET /health`.

## Driving it with verify.sh

Preconditions: baseline.

1. Run `verify.sh req health-ok /health`. Expect HTTP `200`, `status` equal to `ok`, and `instance_id` equal to the lowercase SHA-256 fingerprint of the certificate presented over TLS.

## Gotchas

1. `/health` does not touch the vault. A healthy service can still serve the wrong vault. Use `doctor`, which also checks the vault name.
