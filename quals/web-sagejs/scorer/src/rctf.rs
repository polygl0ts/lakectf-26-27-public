use std::time::{Duration, SystemTime, UNIX_EPOCH};

use anyhow::{Context, Result, anyhow};
use hmac::{Hmac, Mac};
use reqwest::Client;
use serde::Serialize;
use sha2::Sha256;
use tokio::time::sleep;
use tracing::warn;
use url::Url;

use crate::{config::Config, scoring::Standing};

type HmacSha256 = Hmac<Sha256>;

const REQUEST_TIMEOUT: Duration = Duration::from_secs(1);
const MAX_ATTEMPTS: u32 = 2;
const RETRY_DELAY: Duration = Duration::from_millis(100);

pub struct Publisher {
    http: Client,
    base_url: Url,
}

impl Publisher {
    pub fn new(config: &Config) -> Result<Self> {
        let http = Client::builder()
            .timeout(REQUEST_TIMEOUT)
            .build()
            .context("failed to build HTTP client")?;
        Ok(Self {
            http,
            base_url: config.rctf_base_url.clone(),
        })
    }

    pub async fn publish(
        &self,
        challenge: &crate::config::ChallengeConfig,
        standings: &[Standing],
    ) -> Result<()> {
        let payload = ScorePayload {
            scores: standings
                .iter()
                .map(|standing| ScoreEntry {
                    user_id: &standing.user_id,
                    points: standing.points,
                })
                .collect(),
        };
        let body = serde_json::to_vec(&payload).context("failed to serialize scores")?;
        let timestamp = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .context("system clock is before the Unix epoch")?
            .as_millis()
            .to_string();
        let signature = sign_webhook(
            &challenge.rctf_dynamic_secret,
            &timestamp,
            &challenge.rctf_challenge_id,
            &body,
        );

        // Retry the exact signed delivery. A 409 confirms that an earlier
        // attempt reached rCTF and can therefore be treated as success.
        let score_url = score_webhook_url(self.base_url.clone(), &challenge.rctf_challenge_id)?;
        for attempt in 1..=MAX_ATTEMPTS {
            let (error, retryable) = match self
                .http
                .post(score_url.clone())
                .header("content-type", "application/json")
                .header("x-rctf-timestamp", &timestamp)
                .header("x-rctf-signature", &signature)
                .body(body.clone())
                .send()
                .await
            {
                Ok(response) if response.status().is_success() || response.status() == 409 => {
                    return Ok(());
                }
                Ok(response) => {
                    let status = response.status();
                    let response_body = response.text().await.unwrap_or_default();
                    (
                        anyhow!("rCTF returned {status}: {response_body}"),
                        status.is_server_error(),
                    )
                }
                Err(error) => (error.into(), true),
            };

            if !retryable || attempt == MAX_ATTEMPTS {
                return Err(error).context("could not publish scores to rCTF");
            }

            warn!(attempt, error = %error, "score publication failed; retrying");
            sleep(RETRY_DELAY).await;
        }

        unreachable!("publication loop always returns")
    }
}

#[derive(Serialize)]
struct ScorePayload<'a> {
    scores: Vec<ScoreEntry<'a>>,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ScoreEntry<'a> {
    user_id: &'a str,
    points: i64,
}

fn sign_webhook(secret: &str, timestamp: &str, challenge_id: &str, body: &[u8]) -> String {
    let mut mac =
        HmacSha256::new_from_slice(secret.as_bytes()).expect("HMAC accepts keys of any length");
    mac.update(timestamp.as_bytes());
    mac.update(b".");
    mac.update(challenge_id.as_bytes());
    mac.update(b".");
    mac.update(body);
    format!("sha256={}", hex::encode(mac.finalize().into_bytes()))
}

fn score_webhook_url(mut base_url: Url, challenge_id: &str) -> Result<Url> {
    base_url.set_query(None);
    base_url.set_fragment(None);
    base_url
        .path_segments_mut()
        .map_err(|_| anyhow::anyhow!("RCTF_BASE_URL cannot be used as a base URL"))?
        .pop_if_empty()
        .extend(["api", "v2", "challs", challenge_id, "scores"]);
    Ok(base_url)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn signature_matches_rctf_format() {
        let signature = sign_webhook(
            "secret",
            "1700000000000",
            "sagejs",
            br#"{"scores":[{"userId":"team","points":500}]}"#,
        );
        assert_eq!(
            signature,
            "sha256=9972b4e259e18a2ce15b2a95bba151736ec80584ef8e9b4528e79bb3c036adbd"
        );
    }

    #[test]
    fn webhook_url_encodes_challenge_id() {
        let url =
            score_webhook_url("http://rctf:8080/".parse().unwrap(), "sage js/qualifier").unwrap();
        assert_eq!(
            url.as_str(),
            "http://rctf:8080/api/v2/challs/sage%20js%2Fqualifier/scores"
        );
    }
}
