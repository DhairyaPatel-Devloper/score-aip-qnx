# Dashboard HTTP endpoints (/docs/reference/http)

`demo_drive -H 8080` runs a small HTTP server on the target itself, QNX or Linux. Open the target's address in a browser: the page needs nothing else, no internet and no build step.

<Cards>
<Card title="GET /" description="The dashboard: one HTML page with its fonts inside (demo/drive_ui.html, embedded in the binary). Also at /index.html." />

<Card title="GET /events" description="text/event-stream: one JSON frame every 100 ms, for as long as the drive runs. At most 8 streams at once." />

<Card title="GET /state" description="application/json: the latest frame, once. For a script or a health check." />
</Cards>

| Request | Answer |
|---|---|
| `GET /`, `GET /index.html` | `200`, `text/html`: the dashboard |
| `GET /events` | `200`, `text/event-stream`: `data: {frame}` every 100 ms |
| `GET /state` | `200`, `application/json`: the latest frame |
| any other path | `404 Not Found` |
| any other method | `405 Method Not Allowed` |

<Callout title="Not a general web server">
POSIX sockets only (on QNX linked with `-lsocket`), one request per connection, GET only, at most 8 event streams. It exists so a browser on the host can watch the target: QEMU forwards the port with `-netdev user,hostfwd=tcp::8080-:8080`.
</Callout>

## GET /state [#get-state]

```sh title="the latest frame"
curl -s http://TARGET:8080/state
```

## GET /events [#get-events]

```sh title="watch the frames"
curl -N http://TARGET:8080/events
```

Each message is `data: {json}`, one frame of the drive. The fields:

<TypeTable />

```json title="a frame from the QNX run (first fields)"
{
 "t": 20.94,
 "os": "qnx",
 "tag": "qnx-qemu",
 "v": 5.34,
 "obst": 21.0,
 "kind": "pedestrian",
 "road": "wet",
 "cls": "CAUTION",
 "raw": "CAUTION",
 "mode": "CAUTION",
 "fault": 0,
 "collisions": 0
}
```

## Replays [#replays]

The same frames, recorded with `demo_drive -T`, make a trace (`drive_trace.jsonl`). The page plays one from `?trace=FILE`, or embedded by `tools/make_replay.py`. In a replay `?t=S` starts at S seconds, `?still` shows one frame, `?embed` hides the transport, and a parent page can drive it with `postMessage({type: "twinlane", cmd: "seek", t})`, as the [drive demo](/demo) does.