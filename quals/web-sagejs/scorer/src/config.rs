use std::{
    collections::HashMap,
    env,
    path::{Path, PathBuf},
};

use anyhow::{Context, Result, bail};
use serde::Deserialize;
use url::Url;

pub const BIND_ADDRESS: &str = "0.0.0.0:3000";
pub const DATABASE_PATH: &str = "/data/scorer.sqlite3";

/// Per-challenge scoring configuration, read from `SCORER_CONFIG_DIR`.
///
/// The webhook secret is deliberately not part of the file: it comes from
/// `KOTH_DYNAMIC_SECRETS`, keyed by challenge id.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ChallengeConfig {
    pub rctf_challenge_id: String,
    #[serde(skip)]
    pub rctf_dynamic_secret: String,
    pub scoring_type: crate::scoring::ScoringType,
}

impl ChallengeConfig {
    pub fn from_filename(filename: &Path) -> Result<Self> {
        if !filename.is_file() {
            bail!("{} is not a file", filename.display());
        }
        let reader = std::io::BufReader::new(std::fs::File::open(filename)?);
        let res: Self = serde_json::from_reader(reader)?;
        res.scoring_type
            .validate()
            .with_context(|| format!("Validation of {}", filename.display()))?;

        Ok(res)
    }
}

pub struct Config {
    pub scorer_secret: String,
    pub rctf_base_url: Url,
    pub challenges: HashMap<String, ChallengeConfig>,
    pub end_time_ms: Option<u128>,
}

impl Config {
    pub fn from_env() -> Result<Self> {
        let scorer_secret = required_env("SCORER_SECRET")?;
        let rctf_base_url = required_env("RCTF_BASE_URL")?
            .parse::<Url>()
            .context("RCTF_BASE_URL must be a valid HTTP(S) URL")?;
        if !matches!(rctf_base_url.scheme(), "http" | "https") {
            bail!("RCTF_BASE_URL must use HTTP or HTTPS");
        }
        let config_dir = PathBuf::from(required_env("SCORER_CONFIG_DIR")?);
        if !config_dir.is_dir() {
            bail!(
                "SCORER_CONFIG_DIR ({}) is not a directory",
                config_dir.display()
            );
        }
        let mut challenges = HashMap::new();
        for entry in config_dir.read_dir()? {
            let file_name = config_dir.join(entry?.file_name());
            if file_name.extension().is_none_or(|e| e != "json") {
                continue;
            }
            let cfg = ChallengeConfig::from_filename(&file_name)?;
            challenges.insert(cfg.rctf_challenge_id.clone(), cfg);
        }

        // `KOTH_DYNAMIC_SECRETS` maps challenge ids to their webhook secret.
        let secrets: HashMap<String, String> =
            serde_json::from_str(&required_env("KOTH_DYNAMIC_SECRETS")?)
                .context("KOTH_DYNAMIC_SECRETS must be a JSON object of challenge id to secret")?;
        for (challenge_id, challenge) in &mut challenges {
            let secret = secrets.get(challenge_id).cloned().with_context(|| {
                format!("KOTH_DYNAMIC_SECRETS has no entry for challenge {challenge_id}")
            })?;
            if secret.is_empty() {
                bail!("KOTH_DYNAMIC_SECRETS entry for challenge {challenge_id} is empty");
            }
            challenge.rctf_dynamic_secret = secret;
        }

        // unset by rCTF for admin bot
        let end_time_ms = match env::var("END_TIME_MS") {
            Ok(value) => Some(
                value
                    .parse::<u128>()
                    .ok()
                    // Not seconds
                    .filter(|end| *end > 1_000_000_000_000)
                    .context("END_TIME_MS must be a Unix timestamp in milliseconds")?,
            ),
            Err(_) => None,
        };
        if end_time_ms.is_none()
            && challenges.values().any(|challenge| {
                matches!(
                    challenge.scoring_type,
                    crate::scoring::ScoringType::Score { .. }
                )
            })
        {
            bail!("END_TIME_MS must be set when a Score scoring type is configured");
        }

        Ok(Self {
            scorer_secret,
            rctf_base_url,
            challenges,
            end_time_ms,
        })
    }
}

fn required_env(name: &str) -> Result<String> {
    let value = env::var(name).with_context(|| format!("{name} must be set"))?;
    if value.is_empty() {
        bail!("{name} must not be empty");
    }
    Ok(value)
}
