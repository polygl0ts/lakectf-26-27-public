use anyhow::{Result, bail};

#[derive(PartialEq, Eq, serde::Deserialize)]
pub enum ScoreKind {
    Minimize,
    Maximize,
}

#[derive(serde::Deserialize)]
pub enum ScoringType {
    Placement {
        kind: ScoreKind,
        max_points: i64,
        decay: f64,
    },
    Score {
        kind: ScoreKind,
        base_points: i64,
        max_extra_points: i64,
        decay: f64,
    },
}

impl ScoringType {
    pub fn bigger_is_better(&self) -> bool {
        match self {
            ScoringType::Placement { kind, .. } | ScoringType::Score { kind, .. } => {
                kind == &ScoreKind::Maximize
            }
        }
    }

    pub fn calculate_standings(&self, results: &[(String, i64)], game_over: bool) -> Vec<Standing> {
        let base_points = match self {
            ScoringType::Placement { .. } => 0,
            ScoringType::Score { base_points, .. } => *base_points,
        };

        let best_score = results.first().map(|r| r.1).unwrap_or(0);

        let dyn_points = |start_rank: usize, end_rank: usize, score: i64| -> i64 {
            match self {
                ScoringType::Placement {
                    kind: _,
                    max_points,
                    decay,
                } => {
                    let reward_sum: f64 = (start_rank + 1..=end_rank)
                        .map(|rank| {
                            *max_points as f64 / (1.0 + *decay * (rank as f64 - 1.0)).sqrt()
                        })
                        .sum();
                    (reward_sum / (end_rank - start_rank) as f64).round() as i64
                }
                ScoringType::Score {
                    kind: _,
                    base_points: _,
                    max_extra_points,
                    decay,
                } => {
                    // WARNING: this assumes all scores > 0
                    (game_over as i64
                        * (*max_extra_points as f64
                            * (best_score.min(score) as f64 / best_score.max(score) as f64)
                                .powf(*decay))
                        .round() as i64)
                        .clamp(0, *max_extra_points)
                        + (1 - game_over as i64) * (results.len() - end_rank) as i64
                }
            }
        };

        let mut standings = Vec::with_capacity(results.len());
        let mut start = 0;

        while start < results.len() {
            let cur_score = results[start].1;
            let mut end = start + 1;
            while end < results.len() && results[end].1 == cur_score {
                end += 1;
            }

            let points = base_points + dyn_points(start, end, cur_score);
            let place = start + 1;

            for (user_id, cur_score) in &results[start..end] {
                standings.push(Standing {
                    user_id: user_id.clone(),
                    best_score: *cur_score,
                    place,
                    points,
                });
            }
            start = end;
        }

        standings
    }

    pub fn validate(&self) -> Result<()> {
        match self {
            ScoringType::Placement {
                kind: _,
                max_points,
                decay,
            } => {
                if *max_points <= 0 {
                    bail!("max_points must be a positive integer")
                }
                if !decay.is_finite() || *decay < 0.0 {
                    bail!("decay must be a non-negative finite number")
                }
            }
            ScoringType::Score {
                kind: _,
                base_points,
                max_extra_points,
                decay,
            } => {
                if *base_points < 0 {
                    bail!("base_points must be non-negative")
                }
                if *max_extra_points <= 0 {
                    bail!("max_extra points must be a positive integer")
                }
                if !(decay.is_finite() && *decay > 0.0) {
                    bail!("decay should be finite and > 0")
                }
            }
        };

        Ok(())
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Standing {
    pub user_id: String,
    pub best_score: i64,
    pub place: usize,
    pub points: i64,
}

#[cfg(test)]
mod tests {
    use super::*;

    fn result(user: &str, length: i64) -> (String, i64) {
        (user.into(), length)
    }

    fn placement_type() -> ScoringType {
        ScoringType::Placement {
            kind: ScoreKind::Minimize,
            max_points: 500,
            decay: 0.5,
        }
    }

    fn score_type() -> ScoringType {
        ScoringType::Score {
            kind: ScoreKind::Minimize,
            base_points: 250,
            max_extra_points: 250,
            decay: 0.5,
        }
    }

    #[test]
    fn rewards_distinct_places() {
        let standings = placement_type().calculate_standings(
            &[
                result("first", 10),
                result("second", 20),
                result("third", 30),
            ],
            true,
        );

        assert_eq!(standings[0].points, 500);
        assert_eq!(standings[1].points, 408);
        assert_eq!(standings[2].points, 354);
        assert_eq!(
            standings
                .iter()
                .map(|entry| entry.place)
                .collect::<Vec<_>>(),
            [1, 2, 3]
        );
    }

    #[test]
    fn tied_teams_share_all_occupied_rewards() {
        let standings = placement_type().calculate_standings(
            &[
                result("a", 10),
                result("b", 10),
                result("c", 20),
                result("d", 20),
                result("e", 20),
            ],
            true,
        );

        // round((P(1) + P(2)) / 2)
        assert_eq!((standings[0].place, standings[0].points), (1, 454));
        assert_eq!((standings[1].place, standings[1].points), (1, 454));
        // round((P(3) + P(4) + P(5)) / 3)
        assert_eq!((standings[2].place, standings[2].points), (3, 319));
        assert_eq!((standings[4].place, standings[4].points), (3, 319));
    }

    #[test]
    fn score_distinct() {
        let standings =
            score_type().calculate_standings(&[result("better", 10), result("worse", 20)], false);

        // Provisional points are the base plus the number of compressed ranks below.
        assert_eq!((standings[0].place, standings[0].points), (1, 251));
        assert_eq!((standings[1].place, standings[1].points), (2, 250));
    }

    #[test]
    fn score_tied() {
        let standings =
            score_type().calculate_standings(&[result("a", 10), result("b", 10)], false);

        // There are no lower compressed ranks, so both only get the base points.
        assert_eq!((standings[0].place, standings[0].points), (1, 250));
        assert_eq!((standings[1].place, standings[1].points), (1, 250));
    }

    #[test]
    fn score_both() {
        let standings = score_type().calculate_standings(
            &[
                result("better", 10),
                result("tied_a", 20),
                result("tied_b", 20),
            ],
            false,
        );

        // Two distinct scores, so the leader beats one compressed rank, not two teams.
        assert_eq!((standings[0].place, standings[0].points), (1, 252));
        assert_eq!((standings[1].place, standings[1].points), (2, 250));
        assert_eq!((standings[2].place, standings[2].points), (2, 250));
    }
}
