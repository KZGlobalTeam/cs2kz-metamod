# Replay store

Server owners can optionally configure their servers to use a remote replay store through HTTP or an S3-compatible service such as Cloudflare R2 instead of depending on local disk for replays.
New replays are uploaded according to `includeGlobal`, and local files become eligible for cleanup after their required uploads finish. Downloaded replays are cached separately.
Replays already on disk before the store is set up are left alone.

The store is required to support `PUT`, `GET` and `HEAD` methods.
A custom store can add a query endpoint, which lets `!replays` and the menus see replays that aren't on the server's disk.

Normal replay storage never deletes objects from the store. The diagnostic command deletes only its own temporary object.
This document only describes the plugin's behavior and its interaction with the store. The store's own logic, such as its retention policy, is outside of the plugin's scope.

## Configuration

The store is set up in the `store` block of the `replays` block in `cfg/cs2kz-server-config.txt`.
A `store` block with an `uploadUrl` turns on the HTTP provider (the default). For S3-compatible storage, use `provider "s3"` as described below.

The following example and option table describe the HTTP provider:

```
"replays"
{
	"store"
	{
		"uploadUrl"		"https://replays.example.com/kz/{map}/{id}.replay"
		"downloadUrl"	"https://replays.example.com/kz/{map}/{id}.replay"
		"queryUrl"		""
		"auth"			""
		"includeGlobal"	"true"
	}
}
```

| Option          | Description                                                                                                                                     |
| --------------- | ----------------------------------------------------------------------------------------------------------------------------------------------- |
| `uploadUrl`     | Where replays are uploaded with `PUT`.                                                                                                          |
| `downloadUrl`   | Where replays are downloaded with `GET` and checked with `HEAD`. Without it the server uploads but never reads from the store.                  |
| `queryUrl`      | The optional query endpoint.                                                                                                                    |
| `auth`          | Sent unchanged as the `Authorization` header of every request, for example `Basic a3o6c2VjcmV0` or `Bearer ...`. Nothing is sent if it's empty. |
| `includeGlobal` | Whether to also upload global runs the API already has. With `false` a global run is only uploaded if its API upload fails.                     |

`{id}` is the replay's UUID and `{map}` the name of the map it was played on.
They are the only placeholders, because a download only ever knows those two.
`{map}` is percent-encoded.

### S3-compatible storage

For Cloudflare credentials, custom domains, security rules, and caching, see the [R2 setup guide](replay-r2.md).

Use this instead of the HTTP `store` block, inside **`ServerCfg → replays`**:

```
"store"
{
	"provider"              "s3"
	"includeGlobal"         "true"
	"downloadUrl"           ""
	"downloadFallbackToS3"  "false"
	"queryUrl"              ""
	"auth"                  ""
	"s3"
	{
		"endpoint"        "https://s3.example.com"
		"bucket"          "cs2kz-replays"
		"region"          "us-east-1"
		"accessKeyId"     "YOUR_S3_ACCESS_KEY_ID"
		"secretAccessKey" "YOUR_S3_SECRET_ACCESS_KEY"
		"prefix"          "replays"
	}
}
```

Create a bucket and S3 credentials with read/write access; the [diagnostic command](#verify-s3-storage) also needs delete permission. Set `endpoint`, `bucket`, and `region` for your provider. The endpoint must be an HTTPS hostname without a bucket, path, query, or port; a trailing slash is accepted. Keep credentials in the server's private configuration.

The plugin signs S3 requests with AWS Signature V4 using the existing HTTP transport and crypto libraries; no AWS SDK is required. `region` defaults to `auto` for R2; other services require their signing region. The server clock must be correct. Each attempt gets a fresh signature, and authorization headers are redacted from HTTP debug logs.

This client uses path-style addressing (`https://endpoint/bucket/key`) and long-lived access keys. Other services must support that addressing style, HTTPS DNS endpoints on the default port, and SigV4 for the configured region. Virtual-host-only endpoints and temporary credentials requiring a session token are not supported.

Objects use `<prefix>/<UUID>.replay`, independent of the map. `prefix` defaults to `replays`; an empty prefix stores objects at the bucket root. A prefix may contain UTF-8 and nested folders, but must not start/end with `/` or contain empty, `.` or `..` segments. Share the same bucket and prefix between servers using the same replay database.

`includeGlobal` follows the HTTP option described above; neither setting disables official submissions or uploads.

Run `kz_reload_config` after changing configuration. Restart the server after replacing the plugin binary.

S3 mode ignores `uploadUrl`; uploads always use the signed S3 endpoint. `queryUrl` is independent of object storage and can point to a self-hosted [query service](#optional-query-endpoint). In S3 mode, `auth` is sent only to that query service, never to S3 object requests or the public download URL. With an empty `downloadUrl`, HEAD checks and downloads use signed S3 requests. To read through a public HTTP endpoint or CDN instead, set `downloadUrl` alongside the `s3` block, for example:

```text
"downloadUrl" "https://replays.example.com/replays/{id}.replay"
```

This URL is used for both GET and HEAD. Include the object prefix (`replays` in this example) in the URL; the plugin does not add it automatically. The HTTP download endpoint receives neither S3 credentials nor the store's `auth` header. It must serve replay files without browser challenges or interactive login. By default, failed downloads fall back directly to the global API. Set `downloadFallbackToS3 "true"` alongside `downloadUrl` to retry failed HTTP GET/HEAD requests once through signed S3 first. This option defaults to `false`, applies only to the S3 provider with a nonempty `downloadUrl`, and also covers menu availability checks. HTTP status errors, transport errors, and empty or unreadable GET responses trigger fallback. The transport layer does not validate nonempty `200` responses as replay files. Signed S3 download failures still fall back to the global API during normal playback; there is no retry loop.

The existing database provides replay UUIDs for leaderboard/profile buttons. The S3 provider does not build a metadata index or query service itself. Without `queryUrl`, `!replays` and partial UUID searches are limited to local files; configuring a query service enables remote searches and batch metadata lookups. Known UUIDs can be downloaded without a query service. Back up the database along with the objects.

The normal upload ledger, retry delays, download cache, API fallback and local cleanup policy still apply. The S3 provider accepts only 2xx as upload success: 409/412 are retried rather than assumed to mean the replay exists. Selecting `provider "s3"` keeps store mode active even if its configuration is incomplete, so pending files remain protected while configuration is repaired. Do not change bucket/prefix while uploads are pending unless you intend to send them to the new location.

S3 support uses single-object upload/download/availability requests, plus deletion of temporary diagnostic objects. It does not list buckets, delete normal replay objects, create buckets, perform multipart uploads or maintain an additional index.

Successful transfers are logged on the Replays channel at INFO level:

```text
[S3] Uploaded replay <UUID> (<bytes> bytes).
[S3] Downloaded replay <UUID> (<bytes> bytes) to kzreplays/downloads/<UUID>.replay.
[HTTP] Downloaded replay <UUID> (<bytes> bytes) to kzreplays/downloads/<UUID>.replay.
```

The upload message requires a successful S3 response. Download messages are emitted only after the downloaded file is written to the local cache. Signed S3 downloads use `[S3]`; HTTP store downloads (including the S3 provider's `downloadUrl` override) use `[HTTP]`. The HTTP label identifies the download route, not a CDN cache hit; inspect the CDN response headers to confirm caching. Local cache hits and downloads from the global API do not emit these messages.

## Verify S3 storage

For a quick connectivity check, run `kz_replay_store_test` in the **server console** after loading the configuration. It requires `provider "s3"` and:

- Validates the local S3 configuration, then uploads a small diagnostic object with a fresh UUID.
- Checks HEAD and GET through the configured download route: `downloadUrl` when set, otherwise signed S3 requests.
- Honors `downloadFallbackToS3` for HEAD/GET and logs the actual route, including any switch from HTTP to signed S3.
- Compares the downloaded bytes with the original payload, then deletes the diagnostic object through signed S3. `PASSED` requires both successful transfers and cleanup.
- Logs the HTTP status and available `CF-Ray`, `CF-Mitigated`, and `CF-Cache-Status` headers to help diagnose permissions, challenges, and caching.

Only one test runs at a time. Do not reload configuration during a test. It never falls back to the global API or writes to the replay database or local cache. Cleanup is attempted after transfer success or failure, so the test credential also needs permission to delete objects. If cleanup fails, or the server stops during a test, manually remove the diagnostic object named in the log. It is not a playable replay. Deleting the R2 object does not purge copies already cached by the CDN.

### Expected diagnostic output

The following examples use placeholders for UUIDs, object prefixes, and byte counts. The common `[CS2KZ::Replays] [INFO]` or `[WARN]` prefix is omitted. Service-specific response headers may also appear; see the [R2 guide](replay-r2.md#configure-cdn-caching) for Cloudflare cache statuses.

**Successful upload and HTTP/CDN download:**

```text
[Store test] Starting PUT -> HEAD -> GET -> DELETE. Do not reload configuration while the test is running.
[Store test] Temporary diagnostic object: <prefix>/<UUID>.replay. Cleanup will be attempted after success or failure.
[Store test] [S3] PUT: HTTP 200.
[Store test] [HTTP] HEAD: HTTP 200.
[Store test] [HTTP] GET: HTTP 200.
[Store test] [HTTP] GET content verified (<bytes> bytes).
[Store test] [S3] DELETE: HTTP 204.
[Store test] Diagnostic object removed.
[Store test] PASSED: upload, HEAD/GET, content verification and cleanup.
```

This confirms S3 write access, HTTP HEAD/GET access, matching file contents, and successful cleanup. It does not prove a CDN cache hit.

With an empty `downloadUrl`, the HEAD/GET lines show `[S3]` instead of `[HTTP]`; this verifies signed S3 reads rather than CDN access.

**HTTP download fails and S3 fallback succeeds:**

With `downloadFallbackToS3 "true"`, a GET returning 403 after a successful HEAD can produce this excerpt:

```text
[HTTP] Replay GET failed (HTTP 403 or unreadable/empty body).
[S3] Retrying replay <UUID> GET via signed S3 (downloadFallbackToS3 enabled).
[Store test] [S3] GET: HTTP 200.
[Store test] [S3] GET content verified (<bytes> bytes).
[Store test] [S3] DELETE: HTTP 204.
[Store test] Diagnostic object removed.
[Store test] PASSED: upload, HEAD/GET, content verification and cleanup.
```

The test passes because the configured fallback works; the HTTP/CDN problem still needs attention. HEAD failures follow the same fallback policy. With fallback disabled, a failed HTTP request ends the transfer test and proceeds to cleanup without reporting `PASSED`.

**Transfers succeed but cleanup fails:**

```text
[Store test] [HTTP] GET content verified (<bytes> bytes).
[Store test] [S3] DELETE: HTTP 403.
[Store test] FAILED to clean up diagnostic object <prefix>/<UUID>.replay; remove it from the bucket manually.
```

No `PASSED` message is emitted. Check delete permission and remove the named diagnostic object manually. Successful cleanup after a failed transfer also does not turn that transfer failure into a pass.

### Verify playback with a real replay

Startup validation only checks local configuration fields. It does not contact S3 or verify credentials and permissions. The diagnostic command checks transfers, but game playback still needs a real replay:

1. Play for about 20 seconds, then run `kz_rpsave 20` in the client console and record the full UUID. Manual replays are not uploaded to the official API, making them useful for checking your own store. A replay from a normal run can also be used.
2. Check for `[S3] Uploaded replay <UUID> (<bytes> bytes).` in the server log and `<prefix>/<UUID>.replay` in the bucket. `Replay saved` only confirms a local save; an `Uploaded replay` message from the Global channel only confirms the official upload.
3. After confirming the upload, move `game/csgo/kzreplays/<UUID>.replay` and `kzreplays/downloads/<UUID>.replay`, if present, to a backup directory. This prevents local file hits. Keep the cloud object in place.
4. On the map where the replay was recorded, run `kz_replay <full-UUID>`.
5. Expect `[HTTP] Downloaded replay ...` when using a custom domain, or `[S3] Downloaded replay ...` for a signed S3 download. These messages are logged after the file is successfully written to the local cache.
6. Confirm that the file reappears in `kzreplays/downloads`, its size and SHA256 match the original, and playback works.
7. If using a CDN, verify cache hits separately. The `[HTTP]` log identifies the download route, not its cache status; see [R2 caching](replay-r2.md#configure-cdn-caching) for Cloudflare.

## Replay files

A replay file starts with a little-endian u32 length, followed by that many bytes of the protobuf `ReplayHeader` from `protobuf/kz_replay.proto`, followed by the tick data.
A store that wants metadata such as the player, map, course, mode or time can read it from the header.
The plugin uploads the file exactly as it is on disk.

## Required

These request examples describe the HTTP provider. S3 uses signed requests as described [above](#s3-compatible-storage); its public `downloadUrl` receives no `Authorization` header.

### Upload

```
PUT <uploadUrl>
Authorization: <auth>
Content-Type: application/octet-stream

<replay file>
```

Any 2xx means the store has the replay.
For the HTTP provider, so do `409` and `412`, because replay UUIDs are unique: a store that refuses to overwrite an existing file answers a repeated upload with one of them. The S3 provider retries these statuses.
Uploading the same URL again is always safe.

Anything else is retried, and uploads never give up:

- After a 5xx, a `408`, a `429` or no response, the plugin waits 2 seconds, 10 seconds, a minute and then 5 minutes between attempts.
- After any other status, the plugin retries every hour and logs a warning. These usually mean a setup problem such as wrong credentials or a size limit, which the owner can fix without losing replays.

At most 2 uploads run at once.

### Download

```
GET <downloadUrl>
Authorization: <auth>
```

A `200` with the replay file as its body means the store has it.
Anything else means it doesn't.

### Availability

```
HEAD <downloadUrl>
Authorization: <auth>
```

`200` means the store has the replay.
Anything else means it isn't there yet.

## Optional: query endpoint

Both HTTP and S3 providers can use an independent HTTP endpoint dedicated to searching replays. Configure `queryUrl` in the `store` block and, if needed, `auth` for its `Authorization` header. This query request does not use S3 signing. The service needs to support all of the parameters below for `!replays` to work properly.

```
GET <queryUrl>?<parameters>
Authorization: <auth>
```

Parameter values are percent-encoded.
All string matching is case-insensitive.

### Lookups by ID

These cover every replay type.

| Parameter                     | Matches                               |
| ----------------------------- | ------------------------------------- |
| `id`, repeated up to 50 times | replays with exactly these UUIDs      |
| `idsubstring`                 | replays whose UUID contains this text |

### Searches

The parameter names are the arguments `!replays` takes in chat.
`type` is always sent.

| Parameter      | Applies to | Matches                                                                  |
| -------------- | ---------- | ------------------------------------------------------------------------ |
| `type`         | all        | `run`, `jump`, `manual` or `cheater`                                     |
| `map`          | all        | the exact map name, or map names containing it if no map matches exactly |
| `player`       | all        | player names containing it                                               |
| `steamid`      | all        | the player's SteamID64                                                   |
| `course`       | run        | course names containing it                                               |
| `mode`         | run, jump  | mode names or short mode names containing it                             |
| `maxtime`      | run        | a time of at most this many seconds                                      |
| `maxteleports` | run        | at most this many teleports                                              |
| `numstyles`    | run        | exactly this many styles                                                 |
| `jumptype`     | jump       | this jump type number                                                    |
| `mindistance`  | jump       | a distance of at least this                                              |
| `saver`        | manual     | names of the player who saved it containing it                           |
| `saversteamid` | manual     | the SteamID64 of the player who saved it                                 |
| `reason`       | cheater    | reasons containing it                                                    |

A missing parameter doesn't filter.
`offset` and `limit` page through the matches, and the plugin never asks for more than 50.
Runs are sorted fastest first and everything else by UUID, which is oldest first because the UUIDs are v7.

### Response

```json
{
	"total": 132,
	"replays": [{ "id": "019a...", "header": "<base64>" }]
}
```

- `total` counts every match, ignoring `offset` and `limit`.
- `header` is the base64 of the start of the replay file: the u32 length and the header bytes. Both the standard and the URL-safe alphabet work, with or without padding.
- Entries that can't be read are skipped.
- Any status other than `200` counts as a failed search.

The plugin runs every returned header through its own filters and drops what doesn't match, so a store can't show the wrong replays.

### What uses it

| Feature                                            | With a query endpoint                                          | Without                                 |
| -------------------------------------------------- | -------------------------------------------------------------- | --------------------------------------- |
| `!replays` and the replays window                  | the store's replays after the ones on disk                     | only the replays on disk                |
| `!replay <partial UUID>`                           | `idsubstring` if nothing on disk matches                       | only replays on disk                    |
| replay buttons in `!ctop`, `!profile` and `!jstop` | one query per page, and jump top learns the map of each replay | one `HEAD` per row, at most 4 at a time |

## What the server uploads

New non-global replays are uploaded to the store. Global replays are also uploaded when `includeGlobal` is `true`; with `false`, they are uploaded to the store only if the official API upload fails.
Replays already on disk at that point aren't uploaded or deleted.

| Type                              | Uploaded once                                                                                                       |
| --------------------------------- | ------------------------------------------------------------------------------------------------------------------- |
| Jump, manual and cheater          | it is written to disk                                                                                               |
| Run                               | the run's submission is done (a global run's replay is renamed to the UUID the API gives it so waiting is required) |
| Global run the API never answered | the submission gives up, or at the next start of the server, under the UUID it has                                  |

A local file becomes eligible for cleanup when no upload is pending and it has been stored successfully. For global runs, cleanup waits for both destinations to finish attempting their required uploads; either destination can provide the stored copy. With `includeGlobal "false"`, a successful official upload is sufficient without a store upload.
Pending uploads are saved in `kzreplays/archive_index.txt` and resume after a restart.
Note that API uploads don't resume after a restart, so they count as failed.

## Replay searching

To play a replay, the server looks for it in this order:

- its replay folder and download folder,
- the store, using `downloadUrl` when configured and optionally retrying through signed S3 if `downloadFallbackToS3` is enabled,
- the global API (`replayDownloadUrl`).

Downloads are saved to `kzreplays/downloads` and kept for `downloadRetentionDays`.
`{map}` is the current map when playing, because a replay can only be played on its own map.

The replay buttons of the menus check the disk first and then ask the store.
A replay the store has is remembered for 10 minutes. Missing replays do not get cached the same way (the server will re-query the store every time).

The progress bar in course info UI downloads the server record and world record replays it doesn't have.

## Example scenarios

- A player sets a run on a server with a store. The replay is written to disk, uploaded once the submission is done, and deleted from disk once the store confirms it.
- The store is down for a day. Replays pile up on disk and upload once it is back.
- The store rejects uploads because `auth` is wrong. Replays stay on disk, a warning is logged every hour, and they upload once `auth` is fixed.
- A player opens `!ctop` for a run recorded on another server that shares the database and the store. The row gets a replay button once the store answers.
- A player plays a replay that is only in the store. It is downloaded to `kzreplays/downloads` and played from there.
- A store is added to a server that already has replays on disk. New replays are uploaded and the old ones stay on disk until the owner moves them.
- A player opens `!ctop` while another server's upload of a replay is still running. The row has no button, and it gets one the next time the menu asks once the upload is done.

## Notes

- Without a query endpoint, jump top can't tell which map a stored replay is from and looks it up under the current map. With `{map}` in `downloadUrl`, a replay of another map isn't found and gets no button. Without `{map}`, it gets a button and loading it gives the usual wrong map message.
- An HTTP provider without a `downloadUrl` is only a backup: the server uploads to it but never reads from it. The S3 provider uses signed S3 downloads when `downloadUrl` is empty.
- Removing the `store` block stops the uploads that are still pending at the next start of the server. Their replays and any replays the owner didn't move then fall under the server's [database or files mode](replay-retention.md).
