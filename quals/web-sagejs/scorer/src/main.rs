mod config;
mod database;
mod rctf;
mod scoring;
mod web;

use anyhow::{Context, Result};
use config::{BIND_ADDRESS, Config};
use tokio::net::TcpListener;
use tracing::info;

#[tokio::main]
async fn main() -> Result<()> {
    tracing_subscriber::fmt()
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env()
                .unwrap_or_else(|_| "scorer=info".into()),
        )
        .init();

    let app = web::router(Config::from_env()?).await?;
    let listener = TcpListener::bind(BIND_ADDRESS)
        .await
        .with_context(|| format!("failed to bind to {BIND_ADDRESS}"))?;

    info!(bind_address = BIND_ADDRESS, "scorer listening");
    axum::serve(listener, app)
        .with_graceful_shutdown(shutdown_signal())
        .await?;
    Ok(())
}

async fn shutdown_signal() {
    let ctrl_c = async {
        tokio::signal::ctrl_c()
            .await
            .expect("failed to install Ctrl+C handler");
    };

    #[cfg(unix)]
    let terminate = async {
        tokio::signal::unix::signal(tokio::signal::unix::SignalKind::terminate())
            .expect("failed to install SIGTERM handler")
            .recv()
            .await;
    };

    #[cfg(not(unix))]
    let terminate = std::future::pending::<()>();

    tokio::select! {
        _ = ctrl_c => {},
        _ = terminate => {},
    }
}
