use anyhow::{Context, Result};
use sqlx::{
    SqlitePool,
    sqlite::{SqliteConnectOptions, SqliteJournalMode, SqlitePoolOptions, SqliteSynchronous},
};

use crate::config::DATABASE_PATH;

pub struct Database {
    pool: SqlitePool,
}

impl Database {
    pub async fn open() -> Result<Self> {
        let options = SqliteConnectOptions::new()
            .filename(DATABASE_PATH)
            .create_if_missing(true)
            .journal_mode(SqliteJournalMode::Wal)
            .synchronous(SqliteSynchronous::Full);
        let pool = SqlitePoolOptions::new()
            .max_connections(1)
            .connect_with(options)
            .await
            .with_context(|| format!("failed to open database at {DATABASE_PATH}"))?;

        let database = Self { pool };
        database.initialize().await?;
        Ok(database)
    }

    async fn initialize(&self) -> Result<()> {
        sqlx::query(
            "CREATE TABLE IF NOT EXISTS results (
                 challenge_id TEXT NOT NULL,
                 user_id TEXT NOT NULL,
                 best_score INTEGER NOT NULL,
                 PRIMARY KEY (challenge_id, user_id)
             )",
        )
        .execute(&self.pool)
        .await?;
        Ok(())
    }

    pub async fn save_personal_best_minimize(
        &self,
        challenge_id: &str,
        user_id: &str,
        score: i64,
    ) -> Result<bool> {
        let rows_affected = sqlx::query(
            "INSERT INTO results (challenge_id, user_id, best_score) VALUES (?1, ?2, ?3)
             ON CONFLICT(challenge_id, user_id) DO UPDATE SET best_score = excluded.best_score
             WHERE excluded.best_score < results.best_score",
        )
        .bind(challenge_id)
        .bind(user_id)
        .bind(score)
        .execute(&self.pool)
        .await?
        .rows_affected();
        Ok(rows_affected > 0)
    }

    pub async fn save_personal_best_maximize(
        &self,
        challenge_id: &str,
        user_id: &str,
        score: i64,
    ) -> Result<bool> {
        let rows_affected = sqlx::query(
            "INSERT INTO results (challenge_id, user_id, best_score) VALUES (?1, ?2, ?3)
             ON CONFLICT(challenge_id, user_id) DO UPDATE SET best_score = excluded.best_score
             WHERE excluded.best_score > results.best_score",
        )
        .bind(challenge_id)
        .bind(user_id)
        .bind(score)
        .execute(&self.pool)
        .await?
        .rows_affected();
        Ok(rows_affected > 0)
    }

    pub async fn results_minimize(&self, challenge_id: &str) -> Result<Vec<(String, i64)>> {
        let rows = sqlx::query_as::<_, (String, i64)>(
            "SELECT user_id, best_score FROM results
             WHERE challenge_id = ?1
             ORDER BY best_score ASC, user_id ASC",
        )
        .bind(challenge_id)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows)
    }

    pub async fn results_maximize(&self, challenge_id: &str) -> Result<Vec<(String, i64)>> {
        let rows = sqlx::query_as::<_, (String, i64)>(
            "SELECT user_id, best_score FROM results
             WHERE challenge_id = ?1
             ORDER BY best_score DESC, user_id ASC",
        )
        .bind(challenge_id)
        .fetch_all(&self.pool)
        .await?;

        Ok(rows)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[tokio::test]
    async fn only_keeps_personal_best_minimize() {
        let pool = SqlitePoolOptions::new()
            .max_connections(1)
            .connect("sqlite::memory:")
            .await
            .unwrap();
        let database = Database { pool };
        database.initialize().await.unwrap();

        assert!(
            database
                .save_personal_best_minimize("challenge", "team", 80)
                .await
                .unwrap()
        );
        assert!(
            !database
                .save_personal_best_minimize("challenge", "team", 90)
                .await
                .unwrap()
        );
        assert!(
            database
                .save_personal_best_minimize("challenge", "team", 70)
                .await
                .unwrap()
        );
        assert_eq!(
            database.results_minimize("challenge").await.unwrap(),
            [("team".into(), 70)]
        );
    }

    #[tokio::test]
    async fn only_keeps_personal_best_maximize() {
        let pool = SqlitePoolOptions::new()
            .max_connections(1)
            .connect("sqlite::memory:")
            .await
            .unwrap();
        let database = Database { pool };
        database.initialize().await.unwrap();

        assert!(
            database
                .save_personal_best_maximize("challenge", "team", 80)
                .await
                .unwrap()
        );
        assert!(
            database
                .save_personal_best_maximize("challenge", "team", 90)
                .await
                .unwrap()
        );
        assert!(
            !database
                .save_personal_best_maximize("challenge", "team", 70)
                .await
                .unwrap()
        );
        assert_eq!(
            database.results_maximize("challenge").await.unwrap(),
            [("team".into(), 90)]
        );
    }
}
