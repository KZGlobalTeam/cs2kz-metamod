# Cloudflare R2 replay storage and CDN setup

This guide covers Cloudflare credentials, custom domains, security rules, and caching. Use the [replay store reference](replay-store.md#s3-compatible-storage) for plugin configuration, fallback behavior, diagnostics, and playback verification.

## Obtain R2 credentials

Create a bucket in the Cloudflare dashboard under **Storage & databases → R2 → Overview**, then open **API Tokens → Manage** to create an account or user token:

- Select **Object Read & Write** and restrict access to the replay bucket.
- Set `accessKeyId` to the **Access Key ID** shown in the S3 client credentials.
- Set `secretAccessKey` to the accompanying **Secret Access Key**. Save it when creating the token; it is only displayed once.
- Do not use the Cloudflare API token value as an S3 credential.
- Set `endpoint` to the S3 endpoint, such as `https://ACCOUNT_ID.r2.cloudflarestorage.com`, without the bucket name. For a jurisdiction-specific bucket, use the corresponding endpoint provided by Cloudflare.
- Set `bucket` to the bucket name and `region` to `auto`.

If the dashboard shows `https://ACCOUNT_ID.r2.cloudflarestorage.com/my-bucket`, split it into endpoint `https://ACCOUNT_ID.r2.cloudflarestorage.com` and bucket `my-bucket`.

References: [R2 S3 setup](https://developers.cloudflare.com/r2/get-started/s3/), [R2 credentials](https://developers.cloudflare.com/r2/api/tokens/).

## Connect the plugin

Use the [S3 configuration example](replay-store.md#s3-compatible-storage), replacing its endpoint, bucket, credentials, and region with the R2 values above. Use `provider "s3"` and `region "auto"`. For signed S3 downloads, leave `downloadUrl` empty; no public bucket or custom domain is needed.

For CDN downloads, follow the custom domain and caching steps below, then set `downloadUrl` alongside the `s3` block. The custom domain maps directly to the bucket: include the object prefix and `{id}.replay`, but omit the bucket name. See the reference for [download routing and optional S3 fallback](replay-store.md#s3-compatible-storage).

## Allow downloads through Cloudflare

Bind a download domain under the R2 bucket's **Settings → Custom Domains**. Enabling `r2.dev` is unnecessary; use a custom domain for production CDN caching.

Game servers cannot complete browser challenges. If a request returns `403` with `CF-Mitigated: challenge`, record its `CF-Ray`, timestamp, hostname, and path, then check **Security Events** for the triggering component. If an exact Ray ID search returns no results, try filtering by time range and hostname; a missing event does not prove that the request was allowed.

To match replay downloads:

```text
(starts_with(http.request.uri.path, "/replays/")
 and http.request.method in {"GET" "HEAD"})
```

This expression matches replay paths across all subdomains in the zone. Add `http.host eq "replays.example.com"` to restrict it to one hostname.

- For **URI Path**, enter `/replays/`, not `https://example.com/replays/`. Use **URI Full** when matching a complete URL.
- Allow both GET for downloads and HEAD for existence checks.
- If challenges come from Security Level or Browser Integrity Check, create a custom rule with the **Skip** action for the relevant components and keep request logging enabled.
- Do not select both **All remaining custom rules** and **All remaining custom rules in this phase**. These correspond to `ruleset` and `phase`; selecting both produces `skip action parameters 'phase' and 'ruleset' cannot be used together`.
- **Ordinary Bot Fight Mode cannot be skipped by WAF rules.** Selecting Super Bot Fight Mode rules does not skip ordinary Bot Fight Mode. If it is the source of challenges, disable it in the zone's security settings or use Super Bot Fight Mode with a scoped skip rule. The ordinary mode's toggle affects the entire zone and its subdomains.

References: [Skip options](https://developers.cloudflare.com/waf/custom-rules/skip/options/), [Bot Fight Mode false positives](https://developers.cloudflare.com/bots/troubleshooting/false-positives/).

## Configure CDN caching

A `200` response from the custom domain only confirms that downloading works. Configure an explicit cache rule for `.replay` files; signed S3 API downloads do not use the custom domain's cache.

Create a rule under **Caching → Cache Rules**:

1. Match URI paths starting with `/replays/`, or use the expression above.
2. Set **Cache eligibility** to **Eligible for cache**.
3. Add **Edge TTL** and select **Ignore cache-control header and use this TTL**. One day or one month is suitable for replays with unique UUIDs whose contents are not overwritten.
4. Under **Status code TTL**, add **404 → No store** to avoid caching missing-object responses before uploads finish.
5. Leave other settings at their defaults unless needed, then save and deploy.

Inspect response headers:

| Response | Meaning |
| --- | --- |
| `403` + `CF-Mitigated: challenge` | A browser challenge blocked the request; no replay was retrieved. |
| `200` + `CF-Cache-Status: DYNAMIC` | The download succeeded, but the response did not use the CDN cache. |
| `200` + `CF-Cache-Status: MISS` | This request missed the cache; check subsequent requests. |
| `200` + `CF-Cache-Status: HIT` | Cloudflare served the response from cache. |

Download the same URL repeatedly to check for a transition from MISS to HIT. Different edge locations may each need an initial request to populate their caches. The response's `Cache-Control: max-age` does not necessarily reflect an Edge TTL override, so do not use it alone to determine the edge cache lifetime.

References: [R2 custom domain caching](https://developers.cloudflare.com/r2/buckets/public-buckets/#caching), [Cache Rules settings](https://developers.cloudflare.com/cache/how-to/cache-rules/settings/).

## Verify the setup

Run the server-console diagnostic and playback checks in [Verify S3 storage](replay-store.md#verify-s3-storage), which includes expected success, fallback, and cleanup-failure logs.

For CDN verification, check the actual route and `CF-Cache-Status`. A diagnostic pass through S3 fallback does not prove that HTTP/CDN access works. `DYNAMIC` or `MISS` does not fail the transfer test, but neither proves a cache hit. Each diagnostic invocation creates and deletes a fresh object, so repeatedly running it cannot demonstrate MISS-to-HIT for the same object. Use a real replay URL that remains in the bucket to check cache hits.
