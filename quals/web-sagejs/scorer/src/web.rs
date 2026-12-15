use std::{
    sync::Arc,
    time::{Duration, SystemTime, UNIX_EPOCH},
};

use anyhow::{Context, Result};
use axum::{
    Json, Router,
    extract::{Path, Request, State},
    http::StatusCode,
    middleware::{self, Next},
    response::{IntoResponse, Response},
    routing::{get, post},
};
use serde::{Deserialize, Serialize};
use subtle::ConstantTimeEq;
use tokio::{sync::Mutex, time::interval};
use tracing::{error, info};

use crate::{config::Config, database::Database, rctf::Publisher};

const REPUBLISH_INTERVAL: Duration = Duration::from_secs(30);

struct AppState {
    config: Config,
    database: Database,
    publisher: Publisher,
    updates: Mutex<()>, // Serializes submissions and score publications
}

pub async fn router(config: Config) -> Result<Router> {
    let state = Arc::new(AppState {
        database: Database::open().await?,
        publisher: Publisher::new(&config)?,
        config,
        updates: Mutex::new(()),
    });

    tokio::spawn(republish(state.clone()));

    Ok(Router::new()
        // Authenticated routes
        .route("/submit", post(submit))
        .layer(middleware::from_fn_with_state(state.clone(), authorize))
        // Unauthenticated routes
        .route("/ranking/{challenge_id}", get(ranking))
        .route("/", get(challenges))
        .route("/healthz", get(StatusCode::OK))
        .with_state(state))
}

async fn republish(state: Arc<AppState>) {
    let mut ticks = interval(REPUBLISH_INTERVAL);
    loop {
        ticks.tick().await;
        let _update = state.updates.lock().await;
        // Once the deadline passes, this is what finalizes Score standings.
        let game_over = has_ended(state.config.end_time_ms);
        for challenge in state.config.challenges.values() {
            let result = match results_for(&state.database, challenge).await {
                Ok(results) => {
                    let standings = challenge
                        .scoring_type
                        .calculate_standings(&results, game_over);
                    state.publisher.publish(challenge, &standings).await
                }
                Err(error) => Err(error),
            };
            if let Err(error) = result {
                error!(
                    error = ?error,
                    challenge_id = challenge.rctf_challenge_id,
                    "failed to republish scores to rCTF"
                );
            }
        }
    }
}

async fn results_for(
    database: &Database,
    challenge: &crate::config::ChallengeConfig,
) -> Result<Vec<(String, i64)>> {
    if challenge.scoring_type.bigger_is_better() {
        database
            .results_maximize(&challenge.rctf_challenge_id)
            .await
    } else {
        database
            .results_minimize(&challenge.rctf_challenge_id)
            .await
    }
}

async fn submit(
    State(state): State<Arc<AppState>>,
    Json(submission): Json<Submission>,
) -> Result<Json<SubmissionResponse>, ApiError> {
    if submission.user_id.is_empty() || submission.user_id.len() > 256 {
        return Err(ApiError::bad_request(
            "userId must contain between 1 and 256 bytes",
        ));
    }
    if submission.challenge_id.is_empty() || submission.challenge_id.len() > 256 {
        return Err(ApiError::bad_request(
            "challengeId must contain between 1 and 256 bytes",
        ));
    }

    let challenge: &crate::config::ChallengeConfig = state
        .config
        .challenges
        .get(&submission.challenge_id)
        .ok_or(ApiError::bad_request("Unknown challengeId"))?;

    let game_over = has_ended(state.config.end_time_ms);
    if game_over {
        return Err(ApiError::forbidden("the CTF is over"));
    }

    // Saved before waiting for the lock: the caller may hang up meanwhile.
    let changed = if challenge.scoring_type.bigger_is_better() {
        state
            .database
            .save_personal_best_maximize(
                &submission.challenge_id,
                &submission.user_id,
                submission.score,
            )
            .await
            .context("failed to save result")?
    } else {
        state
            .database
            .save_personal_best_minimize(
                &submission.challenge_id,
                &submission.user_id,
                submission.score,
            )
            .await
            .context("failed to save result")?
    };

    // Keep loading standings and publishing serialized. Otherwise an older,
    // slower request could overwrite newer standings in rCTF.
    let _guard = state.updates.lock().await;
    let results = results_for(&state.database, challenge)
        .await
        .context("failed to load results")?;
    let standings = challenge
        .scoring_type
        .calculate_standings(&results, game_over);
    let own = standings
        .iter()
        .find(|standing| standing.user_id == submission.user_id)
        .cloned()
        .context("saved result was missing from standings")?;

    // Saved all the same: the next republication sends it.
    if let Err(error) = state.publisher.publish(challenge, &standings).await {
        error!(error = ?error, "failed to publish scores to rCTF");
    }
    info!(
        user_id = submission.user_id,
        submitted_score = submission.score,
        best_score = own.best_score,
        place = own.place,
        points = own.points,
        improved = changed,
        "accepted score submission"
    );

    Ok(Json(SubmissionResponse {
        best_score: own.best_score,
        place: own.place,
        points: own.points,
        improved: changed,
    }))
}

fn has_ended(end_time_ms: Option<u128>) -> bool {
    let now_ms = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |elapsed| elapsed.as_millis());
    end_time_ms.is_some_and(|end| now_ms >= end)
}

async fn authorize(
    State(state): State<Arc<AppState>>,
    request: Request,
    next: Next,
) -> Result<Response, ApiError> {
    let provided = request
        .headers()
        .get(axum::http::header::AUTHORIZATION)
        .and_then(|value| value.to_str().ok())
        .and_then(|value| value.strip_prefix("Bearer "))
        .unwrap_or_default();
    // FIXME? This has one global secret, so leaking a single challenge compromises all koth challenges
    let valid = provided.len() == state.config.scorer_secret.len()
        && bool::from(
            provided
                .as_bytes()
                .ct_eq(state.config.scorer_secret.as_bytes()),
        );
    if !valid {
        return Err(ApiError::unauthorized());
    }
    Ok(next.run(request).await)
}

async fn ranking(
    Path(challenge_id): Path<String>,
    State(state): State<Arc<AppState>>,
) -> Result<Json<Vec<RankingResponse>>, ApiError> {
    let challenge: &crate::config::ChallengeConfig = state
        .config
        .challenges
        .get(&challenge_id)
        .ok_or(ApiError::bad_request("Unknown challengeId"))?;

    let results = if challenge.scoring_type.bigger_is_better() {
        state
            .database
            .results_maximize(&challenge_id)
            .await
            .context("failed to load results")?
    } else {
        state
            .database
            .results_minimize(&challenge_id)
            .await
            .context("failed to load results")?
    };

    if results.is_empty() {
        return Ok(Json(vec![]));
    }

    let mut out = Vec::with_capacity(results.len());
    let mut rank = 1;
    let mut prev = results[0].1;
    for (user_id, score) in results {
        if score != prev {
            prev = score;
            rank += 1;
        }
        out.push(RankingResponse { user_id, rank })
    }
    Ok(Json(out))
}

async fn challenges(State(state): State<Arc<AppState>>) -> Result<Json<Vec<String>>, ApiError> {
    Ok(Json(state.config.challenges.keys().cloned().collect()))
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct Submission {
    user_id: String,
    challenge_id: String,
    score: i64,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct SubmissionResponse {
    best_score: i64,
    place: usize,
    points: i64,
    improved: bool,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct RankingResponse {
    user_id: String,
    rank: u32,
}

#[derive(Debug)]
struct ApiError {
    status: StatusCode,
    message: &'static str,
}

impl ApiError {
    fn bad_request(message: &'static str) -> Self {
        Self {
            status: StatusCode::BAD_REQUEST,
            message,
        }
    }

    fn unauthorized() -> Self {
        Self {
            status: StatusCode::UNAUTHORIZED,
            message: "invalid scorer credentials",
        }
    }

    fn forbidden(message: &'static str) -> Self {
        Self {
            status: StatusCode::FORBIDDEN,
            message,
        }
    }
}

impl From<anyhow::Error> for ApiError {
    fn from(error: anyhow::Error) -> Self {
        error!(error = ?error, "internal scorer error");
        Self {
            status: StatusCode::INTERNAL_SERVER_ERROR,
            message: "internal scorer error",
        }
    }
}

impl IntoResponse for ApiError {
    fn into_response(self) -> Response {
        #[derive(Serialize)]
        struct ErrorBody {
            error: &'static str,
        }

        (
            self.status,
            Json(ErrorBody {
                error: self.message,
            }),
        )
            .into_response()
    }
}
