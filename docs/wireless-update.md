# Wireless firmware update

Send a firmware build to the reader over Wi-Fi, after its owner approves it on
the device.

## Protocol

This section is the contract between the firmware, the web page and the Python
script. The version is **1** (`PROTOCOL_VERSION` in
`src/wirelessupdate/Protocol.h`). A client that reads another version from
`/api/status` stops. New optional JSON fields and new error codes do not change
the version: clients ignore fields they do not know, and handle an unknown code
by its HTTP status.

### Overview

1. Read `GET /api/status` and check the version, board and size.
2. Get permission, in one of two ways:
   - **Ask the owner**: send a request, show the short code, and poll until the
     owner answers on the device.
   - **Use a stored key** (a script the owner chose to trust always): get a
     nonce and compute a proof. No dialog appears.
3. Upload the build with the token or the proof. The device checks and stores
   it, then installs it and restarts unless the owner cancels.

| Method | Path | Purpose |
|--------|------|---------|
| `GET` | `/api/status` | Can this device take an update? |
| `POST` | `/api/update/request` | Ask the owner for permission |
| `GET` | `/api/update/request` | Poll for the answer |
| `POST` | `/api/update/nonce` | Get a nonce for a proof |
| `POST` | `/api/update/upload` | Send the build |

The server runs on port 80 while File Transfer is open.

### Common rules

- `POST` bodies are JSON (`Content-Type: application/json`), except the upload.
- Binary values are lowercase hex: 64 characters for a hash, key or proof, and
  32 for a nonce, token or request ID.
- The device creates every ID, nonce, token and key. It ignores any that a
  permission request sends.
- `expiresIn` is a number of whole seconds. Clients use it and do not assume a
  fixed time.
- Errors are `{"error":"<code>"}` with the HTTP status from
  [Error codes](#error-codes).
- A request whose `Origin` header is not the device's own origin gets
  `403 {"error":"denied"}`. Responses on `/api/update/*` never carry
  `Access-Control-*` headers, and a preflight `OPTIONS` is refused.

### Capability: `GET /api/status`

The response has a `wirelessUpdate` object. If it is missing, the device does
not support wireless update and has no `/api/update/*` routes.

```json
{
  "wirelessUpdate": {
    "protocol": 1,
    "board": "x4",
    "slotSize": 6553600,
    "sdPresent": true,
    "sdFree": 1073741824
  }
}
```

| Field | Type | Description |
|-------|------|-------------|
| `protocol` | number | Protocol version |
| `board` | string | Board ID, 1 to 23 characters: the name in the firmware's board tag. X3 and X4 share `x4`. |
| `slotSize` | number | Largest image the device can install, in bytes |
| `sdPresent` | boolean | An SD card is ready |
| `sdFree` | number | Free bytes on the SD card, `0` without a card. It may be slightly old, so the device checks again at upload. |

### Ask for permission: `POST /api/update/request`

```json
{"kind": "script", "name": "my-laptop"}
```

| Field | Type | Description |
|-------|------|-------------|
| `kind` | string | `browser` or `script`. A request with an `Origin` header is always handled as `browser`. |
| `name` | string | Name the owner sees on the device. The device may shorten or clean it. |

The device answers at once, without waiting for the owner:

```json
{"state": "pending", "requestId": "00112233445566778899aabbccddeeff", "code": "K7QX", "expiresIn": 60}
```

`code` has 4 to 6 characters. The client and the device both show it, so the
owner can tell that they are answering the right request. `requestId` gives
access to the answer: the client keeps it private and never shows it.

Errors: `bad_request`, `busy`, `rate_limited`, `not_ready`.

### Poll for the answer: `GET /api/update/request?id=<requestId>`

Poll about once per second. While the owner has not answered, including while the
device asks to confirm **Trust always**:

```json
{"state": "pending", "expiresIn": 42}
```

After **Trust only this time**, `token` allows one upload until it expires:

```json
{"state": "approved", "trust": "once", "token": "0f0e0d0c0b0a09080706050403020100", "expiresIn": 60}
```

After **Trust always** (`script` requests only), the script stores
`computerId` and `key`, then uploads with a [proof](#key-and-proof):

```json
{
  "state": "approved",
  "trust": "always",
  "computerId": "0123456789abcdef",
  "key": "<64 hex characters>"
}
```

`token`, `computerId` and `key` are sent once. Later polls return only `state`
and `trust`. A client that lost them sends a new request.

Errors: `bad_request`, `denied`, `timed_out` (also for an unknown or old
request ID).

### Get a nonce: `POST /api/update/nonce`

```json
{"computerId": "0123456789abcdef"}
```

Response:

```json
{"nonce": "000102030405060708090a0b0c0d0e0f", "expiresIn": 60}
```

A nonce belongs to the computer ID that asked for it and allows one upload until
it expires.

Errors: `bad_request`, `busy`, `rate_limited`, `not_ready`, and `bad_proof` when
the owner removed this computer or the device never knew it. The script then
deletes its key and asks for permission again.

### Send the build: `POST /api/update/upload`

The body is `multipart/form-data` with one file part that holds the `.bin` file.
All other values are query parameters, because the device checks them before it
reads the body:

| Parameter | Needed | Description |
|-----------|--------|-------------|
| `size` | always | File size in bytes, decimal |
| `board` | always | Board ID the build is for |
| `sha256` | with a proof | SHA-256 of the file. Optional with a token, because a browser cannot always compute it. |
| `token` | with a token | The one-use token |
| `computerId`, `nonce`, `proof` | with a proof | Computer ID, nonce and [proof](#key-and-proof) |

An upload has either `token` or the three proof parameters. Anything else is a
`bad_request`.

The device checks in this order: `Origin`, parameters, `not_ready`, `busy`, proof
or token, `wrong_board`, `too_large`, `no_sd`, `not_enough_space`. An accepted nonce or
token is used up, even if a later check or the upload fails.

While the file arrives, the device computes its SHA-256 and looks for a board
tag. A tag that names another board stops the upload with `wrong_board`. An image
without a tag is accepted. A refusal keeps the installed firmware and deletes the
partial file. The device may answer and close the connection before it has read
the whole body, so clients also read the response after a failed send.

Success:

```json
{"state": "staged", "size": 5505024, "sha256": "<SHA-256 the device computed>"}
```

This means the build is on the SD card, **not** that it is installed. The device
then checks the image again, installs it and restarts, so the connection drops.
The owner can still cancel, and the install can still fail, for example when the
file is not a valid image. The device shows that result. Clients report
"sent", never "installed".

Errors: every code except `denied`, `timed_out` and `rate_limited`.
A foreign `Origin` still gets `denied`.

After `bad_proof` here, the script gets a new nonce and tries once more. If that
also fails, it deletes its key and asks for permission again.

### Error codes

| Code | HTTP | Meaning |
|------|------|---------|
| `bad_request` | 400 | A parameter or JSON field is missing or malformed |
| `upload_aborted` | 400 | The upload stopped, its length was not `size`, or the SD card could not store it |
| `denied` | 403 | The owner refused, or the request came from another website |
| `bad_proof` | 403 | Wrong proof, unknown or removed computer, or an unknown, used or expired nonce |
| `bad_token` | 403 | Unknown, used or expired token |
| `busy` | 409 | Another request or upload is active |
| `timed_out` | 410 | The owner did not answer in time, or the request ID is unknown |
| `too_large` | 413 | `size` is larger than `slotSize` |
| `wrong_board` | 422 | The build is for another board |
| `bad_hash` | 422 | The file does not match `sha256` |
| `rate_limited` | 429 | Too many requests from this address |
| `not_ready` | 503 | The device cannot take an update now, for example while it installs one |
| `no_sd` | 503 | No SD card |
| `not_enough_space` | 507 | Not enough free space on the SD card |

### Key and proof

Both values are HMAC-SHA256 with a 32-byte key. `||` joins bytes.

```text
key   = HMAC-SHA256(device secret, computerId)
proof = HMAC-SHA256(key, nonce || file SHA-256 || size || board length || board)
```

| Part | Bytes | Encoding |
|------|-------|----------|
| `computerId` | 16 to 32 | The hex text itself, as ASCII, not decoded |
| `nonce` | 16 | Raw bytes, decoded from hex |
| file SHA-256 | 32 | Raw bytes, decoded from hex |
| `size` | 8 | Unsigned, big-endian |
| board length | 1 | Number of bytes in `board` |
| `board` | 1 to 23 | ASCII, no terminator |

Only the device computes `key`; the script receives it and stores it. The device
does not store it: it derives the key again for each proof, and only for
computers still in its trusted list. Removing a computer therefore makes its key
useless. Proofs are compared in constant time.

`test/wireless_update/vectors.json` has test vectors for both formulas.

### Known limits

- **The key crosses the network once in plain HTTP.** At **Trust always**,
  someone who records that Wi-Fi traffic gets the key and can install firmware
  until the owner removes the computer. Choose **Trust always** only on a network
  you trust.
- The one-use token also travels in plain HTTP. Someone who can read the traffic
  could use it first.
- The build is not encrypted, and nothing proves the device's identity to the
  client.
- The proof shows who sent the build, not that the build is safe.
