# Lesion detector API (version 1)

This is the interface between the greenhouse simulation's edge app and a lesion detection model, for example the team's fine-tuned YOLO.
The edge app sends one camera image per request and gets back boxes around the lesions it should spray.
A model that serves these two endpoints can be plugged into the simulation by changing a URL in the edge profile: nothing else in the simulation depends on the model, its framework or its classes.

A stand-in server with the same API lives in `greenhouse-edge/py/fake_detector/` (`uv run -m fake_detector`), for testing the connection before a real model is served.

## Conventions

- Plain HTTP/1.1, JSON responses (`Content-Type: application/json`, UTF-8).
- Base URL is configurable, for example `http://localhost:8710`. All paths below start with `/v1`.
- Pixel coordinates are in the image that was sent: origin at the top-left corner, x to the right, y down, in pixels (floats allowed).
- One request at a time: the simulation waits for each answer (lockstep), so throughput does not matter, latency does.

## `GET /v1/info`

Called once when a run starts, and by the app's "Test connection" button.

Response `200`:

```json
{
  "name": "yolo11n-tomato-lesion",
  "version": "2027-01-15-a",
  "api_version": "1",
  "classes": ["lesion"]
}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `name` | string | Model name; recorded in every run's database and report. |
| `version` | string | Weights version; change it whenever the weights change, so results can be traced. |
| `api_version` | string | `"1"` for this document. |
| `classes` | list of strings | Labels the model can return. Every box labelled `lesion` is a spray target; other labels are recorded but not sprayed. |

## `POST /v1/predict`

Request:

- Body: the RGB image as PNG (8-bit, 3 channels). Currently 848 × 480; the model may resize internally but must answer in the sent image's pixels.
- `Content-Type: image/png`
- Headers:

| Header | Example | Meaning |
| --- | --- | --- |
| `X-Frame-Id` | `1234` | Frame number in the run; echo it back. |
| `X-Image-Width` | `848` | Width of the image in pixels. |
| `X-Image-Height` | `480` | Height of the image in pixels. |

Response `200`:

```json
{
  "frame_id": 1234,
  "detections": [
    {"box": [696.4, 410.2, 747.7, 437.4], "score": 0.91, "label": "lesion"}
  ],
  "latency_ms": 18.5
}
```

| Field | Type | Meaning |
| --- | --- | --- |
| `frame_id` | integer | The `X-Frame-Id` of the request. |
| `detections` | list | Every detection the model keeps; may be empty. |
| `detections[].box` | 4 numbers | `[x_min, y_min, x_max, y_max]` in pixels, `x_min < x_max`, `y_min < y_max`. |
| `detections[].score` | number | Confidence, 0 to 1. |
| `detections[].label` | string | One of `classes`. |
| `latency_ms` | number | Optional: time the model spent on this image, for the report. |

Return every detection above the model's own low threshold (for example 0.05): the edge app applies its own `score_threshold` (profile `detector.score_threshold`, default 0.25), and the evaluation sweeps scores, so do not filter hard on the server.
Do not run non-maximum suppression across different labels only; overlapping `lesion` boxes on the same lesion should already be merged.

## Errors

Any status other than 200 is an error. The body should be `{"error": "<message>"}`.

| Status | When |
| --- | --- |
| `400` | The body is not a readable PNG, or the size headers do not match it. |
| `503` | The model is not loaded yet or is overloaded. |
| `500` | Anything else. |

What the edge app does with errors and bad answers:

- No answer within `detector.timeout_s` (default 2 s), an error status, or a body that is not the JSON above: the frame counts as "no detections", the error is recorded with the frame, and the run goes on. After `detector.max_errors` (default 10) errors in a row the run stops with a message.
- A box partly outside the image is clipped to it. A box with `x_min >= x_max` or `y_min >= y_max` after clipping, a value that is not a finite number, or a score outside 0..1 is dropped and counted.

## Versioning

A change that breaks this document gets a new path prefix (`/v2`) and a new `api_version`. Adding optional fields to a response does not.
