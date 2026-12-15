# SageJS scorer

Run this container once, all admin bots will connect to it.

## Configuration

### 1. Scorer

Enable dynamic scoring for this challenge in rCTF: https://rctf.osec.io/admin/scoring/#dynamic

| Variable               | Default                  | Purpose                                                                              |
| ---------------------- | ------------------------ | ------------------------------------------------------------------------------------ |
| `SCORER_SECRET`        | required                 | Bearer token accepted from the admin bot                                             |
| `RCTF_BASE_URL`        | required                 | Base URL of the rCTF API                                                             |
| `SCORER_CONFIG_DIR`    | `/config` (in the image) | Directory containing one JSON config per King-of-the-Hill challenge                  |
| `KOTH_DYNAMIC_SECRETS` | required                 | JSON object mapping challenge id to its rCTF webhook secret (`{"web-sagejs":"..."}`) |
| `END_TIME_MS`          | unset                    | Unix ms after which submissions are refused; required when any `Score` config exists |

`KOTH_DYNAMIC_SECRETS` is the same value the deployment pipeline uses; keep the
two in sync. It is never written to `config.d/`.

Then write a JSON config per KotH challenge in `config.d/`. The image carries
them in `/config`: on a push to `main`, the `Quals - KOTH scorers` workflow
checks them, builds the image and deploys it on lake, so a change of
`config.d/` is live a few minutes later. Locally, `compose.yaml` mounts
`config.d/` over it.

```json
{
  "rctf_challenge_id": "web-sagejs",
  "scoring_type": {
    "Placement": { "kind": "Minimize", "max_points": 500, "decay": 0.5 }
  }
}
```

For the positional reward decay factor, [see formula](https://www.desmos.com/calculator/3ropwnyjvo).

### 2. Admin bot

The shared admin-bot container needs `SAGEJS_SCORER_URL=http://scorer:3000` (if both in `rctf_network`) and `SAGEJS_SCORER_SECRET` set to the scorer's `SCORER_SECRET`.

## API

The admin bot submits a successful result with:

```http
POST /submit
Authorization: Bearer <SCORER_SECRET>
Content-Type: application/json

{"userId":"<rCTF team ID>","challengeId":"web-sagejs","score":78}
```

The response includes that team's updated information:

```json
{ "bestScore": 78, "place": 1, "points": 500, "improved": true }
```

`GET /healthz` returns `200` once the scorer is ready. `GET /` lists the
configured challenge ids and `GET /ranking/<challenge id>` lists current ranks.

## Scoring

A team's result is its shortest successful **longest payload length**. Teams are ordered by this length in ascending order.

Each leaderboard position has a base reward following this curve:

$$
P(x) = \frac{P_{\max}}{\sqrt{1 + m\left(x - 1\right)}}
$$

where $x$ is the one-indexed position, $P_{\max}$ is the first-place reward, and $m$ is the configurable `decay` parameter (default: $0.5$).

When multiple teams have the same best length, they share the rewards for all positions occupied by the tie. If $b$ teams have a strictly shorter payload and $t$ teams are tied, the tied teams occupy positions $b + 1$ through $b + t$. Each receives:

$$
\operatorname{score}(b,t) = \frac{1}{t}\sum_{r=b+1}^{b+t} P(r)
$$

Intermediate standings are published as provisional values. `Score` challenges
keep their extra points at zero until `END_TIME_MS`; the 30-second republish
loop then publishes the final values. Submissions are refused once the deadline
has passed.
