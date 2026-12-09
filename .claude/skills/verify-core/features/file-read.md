# File read

The files endpoint streams one indexed vault file's raw bytes with its index hash, and refuses paths outside the vault's allowed set.

## Sub-features

1. `file-bytes` returns the exact file bytes.
2. `file-etag` sets `ETag` to the file's quoted `/v1/manifest` hash, the SHA-256 of the bytes.
3. `file-type` sets `Content-Type` from the file format.
4. `file-missing` returns `404` for a missing file, a directory, an unknown format or a file not in the index.
5. `file-policy` returns `400` for parent segments, excluded folders and symlinks that escape the vault.
6. `file-range` answers a `Range` request with `206`, `Content-Range` and only the requested bytes. An unsatisfiable range gives `416`.
7. `file-conditional` returns `304` with no body when `If-None-Match` matches the `ETag`.

## How to get to it (user POV)

1. `GET /v1/files/<vault-relative path>`.

## Driving it with verify.sh

Preconditions: baseline.

1. **Markdown.** Run `verify.sh req file-md /v1/files/A/Same.md`. Status `200`, body `a`, `ETag: "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"`, `Content-Type: text/markdown`, `Accept-Ranges: bytes`.
2. **Image.** Run `verify.sh req file-png /v1/files/Projects/image.png`. Status `200`, body `png`, `Content-Type: image/png`.
3. **Base.** Run `verify.sh req file-base /v1/files/Notes.base`. Status `200`, `Content-Type: application/yaml`.
4. **Missing.** `verify.sh req file-missing /v1/files/Nope.md` gives `404` and `{"status":404,"message":"File not found: Nope.md"}`. `/v1/files/A` and `/v1/files/notes.txt` also give `404`.
5. **Excluded.** `verify.sh req file-excluded /v1/files/.obsidian/app.json` gives `400`, message `Path is excluded: .obsidian/app.json`.
6. **Parent segment.** `verify.sh req file-parent /v1/files/../etc/hosts` gives `400`, message `Parent segments are not allowed: ../etc/hosts`. `/v1/files/%2E%2E/etc/hosts` gives the same.
7. **Symlink escape.** `verify.sh req file-symlink /v1/files/Escape.md` gives `400`, message `Path escapes the vault: Escape.md`. The body does not contain `outside the vault`.
8. **Range.** Run `verify.sh req file-range /v1/files/Home.md -H 'Range: bytes=4-8'`. Status `206`, body `title`, `Content-Range: bytes 4-8/87`, `Content-Length: 5`. `-H 'Range: bytes=500-600'` gives `416` with `Content-Range: bytes */87`.
9. **Not modified.** Run `verify.sh req file-304 /v1/files/A/Same.md -H 'If-None-Match: "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb"'`. Status `304`, no body.
10. **Not indexed.** Run `ln -s A/Same.md "$(cat "$VERIFY_RUN/root")/Alias.md"`, then `verify.sh req file-unindexed /v1/files/Alias.md`. Status `404`, message `File not found: Alias.md`. The policy allows the in-vault symlink, but the index skips symlinks.

## Gotchas

1. Plain `curl` collapses `..` before sending. `verify.sh req` passes `--path-as-is`. Do not test the path policy with a client that normalizes URLs.
2. Policy failures are `400` and missing files are `404`. A `404` on a traversal attempt means the request never reached the policy.
3. curl writes no `<label>.body` for a `304`. Assert the status and the missing body file.
