use crate::{bridge::{Handle, Prepared, Shared, MAX_STATE}, Result, Session};
use axum::{
    body::{to_bytes, Body},
    extract::{DefaultBodyLimit, State},
    http::{header, HeaderMap, Method, Request, StatusCode},
    middleware::{from_fn, Next},
    response::{Html, IntoResponse, Response},
    routing::{get, post},
    Json, Router,
};
use schema_rs::{
    engine::Command,
    server::{self, AppState, Controller, Runtime},
};
use serde::Deserialize;
use serde_json::{json, Value};
use std::{net::{Ipv4Addr, TcpListener}, path::PathBuf, sync::{Arc, Mutex}, thread, time::{Duration, Instant}};
use tokio::sync::oneshot;

const PORT: u16 = 18792;

#[no_mangle]
pub extern "C" fn schema_session_web_port() -> u16 {
    PORT
}
type ApiError = (StatusCode, &'static str);

pub struct Server {
    stop: Option<oneshot::Sender<()>>,
    thread: Option<thread::JoinHandle<()>>,
}

impl Server {
    fn start(shared: Arc<Shared>, pin: u32) -> Result<Self> {
        if !(1000..=9999).contains(&pin) {
            return Err("Pairing PIN is unavailable".into());
        }
        let listener = TcpListener::bind((Ipv4Addr::UNSPECIFIED, PORT)).map_err(|e| e.to_string())?;
        listener.set_nonblocking(true).map_err(|e| e.to_string())?;
        let (_, project) = shared.state();
        let draft = Runtime::start(project)?;
        let runtime = tokio::runtime::Builder::new_current_thread().enable_all()
            .build().map_err(|e| e.to_string())?;
        let (stop, stopping) = oneshot::channel();
        let token = pin.to_string();
        let routes = routes(shared, draft.controller.clone(), token);
        let thread = thread::Builder::new().name("schema-session-web".into()).spawn(move || {
            runtime.block_on(async move {
                if let Ok(listener) = tokio::net::TcpListener::from_std(listener) {
                    tokio::select! {
                        _ = async { let _ = axum::serve(listener, routes.into_make_service_with_connect_info::<std::net::SocketAddr>()).await; } => {}
                        _ = stopping => {}
                    }
                }
            });
            drop(draft);
        }).map_err(|e| e.to_string())?;
        Ok(Self { stop: Some(stop), thread: Some(thread) })
    }
}

impl Drop for Server {
    fn drop(&mut self) {
        if let Some(stop) = self.stop.take() {
            let _ = stop.send(());
        }
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

#[derive(Clone)]
struct Web {
    shared: Arc<Shared>,
    draft: Controller,
    token: Arc<str>,
    invalid: Arc<Mutex<(Instant, u8)>>,
    draft_base: Arc<Mutex<u64>>,
}

fn routes(shared: Arc<Shared>, draft: Controller, token: String) -> Router {
    let studio = AppState::new(draft.clone(), PathBuf::from("/tmp/schema-session-studio"), Some(token.clone()));
    let base = shared.state().0;
    let web = Web { shared, draft, token: token.into(),
        invalid: Arc::new(Mutex::new((Instant::now(), 0))),
        draft_base: Arc::new(Mutex::new(base)) };
    server::router(studio)
        .route_layer(from_fn(restrict_studio))
        .merge(Router::new()
            .route("/mpc", get(|| async { Html(include_str!("apply.html")) }))
            .route("/mpc/edit", get(|| async { Html(include_str!("touch.html")) }))
            .route("/mpc/touch.css", get(|| async {
                ([(header::CONTENT_TYPE, "text/css; charset=utf-8")], include_str!("touch.css"))
            }))
            .route("/mpc/touch.js", get(|| async {
                ([(header::CONTENT_TYPE, "text/javascript; charset=utf-8")], include_str!("touch.js"))
            }))
            .route("/mpc/apply.js", get(|| async {
                ([(header::CONTENT_TYPE, "text/javascript; charset=utf-8")], include_str!("apply.js"))
            }))
            .route("/mpc/status", get(status))
            .route("/mpc/apply", post(apply))
            .layer(DefaultBodyLimit::max(1024))
            .with_state(web))
}

async fn restrict_studio(request: Request<Body>, next: Next) -> Response {
    let path = request.uri().path();
    let allowed_read = matches!(path,
        "/api/state" | "/api/state/compact" | "/api/catalog" | "/api/history" | "/api/plugins");
    if request.method() == Method::GET && (!path.starts_with("/api/") || allowed_read) {
        return next.run(request).await;
    }
    if request.method() == Method::POST && path == "/api/command" {
        #[derive(Deserialize)]
        struct Body {
            command: Command,
        }
        let (parts, body) = request.into_parts();
        if let Ok(bytes) = to_bytes(body, MAX_STATE).await {
            if let Ok(body) = serde_json::from_slice::<Body>(&bytes) {
                if allows_studio_command(&body.command) {
                    return next.run(Request::from_parts(parts, axum::body::Body::from(bytes))).await;
                }
            }
        }
    }
    StatusCode::FORBIDDEN.into_response()
}

fn allows_studio_command(command: &Command) -> bool {
    match command {
        // The Studio picker and clipboard can replace the source and destination layers atomically.
        Command::Batch { commands } => (1..=2).contains(&commands.len())
            && commands.iter().all(|edit| matches!(edit, Command::ReplaceLayer { .. })),
        Command::SetFixture { .. } | Command::SetProperty { .. } | Command::WrapNode { .. }
        | Command::DeleteNode { .. } | Command::MoveNode { .. } | Command::AddInput { .. }
        | Command::Undo | Command::Redo | Command::SetDriver { .. }
        | Command::SetNodeBypassed { .. } | Command::SetLayerEnabled { .. }
        | Command::ReplaceLayer { .. } => true,
        _ => false,
    }
}

impl Web {
    fn authenticate(&self, headers: &HeaderMap) -> std::result::Result<(), ApiError> {
        let host = headers.get(header::HOST).and_then(|value| value.to_str().ok()).unwrap_or("");
        if let Some(origin) = headers.get(header::ORIGIN).and_then(|value| value.to_str().ok()) {
            if origin != format!("http://{host}") {
                return Err((StatusCode::FORBIDDEN, "Origin differs from the MPC"));
            }
        }
        let candidate = headers.get("x-schema-token").and_then(|value| value.to_str().ok()).unwrap_or("");
        let mut counter = self.invalid.lock().unwrap();
        if counter.0.elapsed() >= Duration::from_secs(15) {
            *counter = (Instant::now(), 0);
        }
        if counter.1 >= 6 {
            return Err((StatusCode::TOO_MANY_REQUESTS, "Retry pairing in 15 seconds"));
        }
        if candidate != self.token.as_ref() {
            counter.1 += 1;
            return Err((StatusCode::UNAUTHORIZED, "Enter the PIN shown in the MPC insert"));
        }
        Ok(())
    }
}

async fn status(State(web): State<Web>, headers: HeaderMap) -> std::result::Result<Json<Value>, ApiError> {
    web.authenticate(&headers)?;
    Ok(Json(json!({"active": web.shared.state().0, "draft": web.draft.current().snapshot.revision})))
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Apply {
    active: u64,
    draft: u64,
}

async fn apply(
    State(web): State<Web>, headers: HeaderMap, Json(request): Json<Apply>,
) -> std::result::Result<Json<Value>, ApiError> {
    web.authenticate(&headers)?;
    let draft = web.draft.current();
    if draft.snapshot.revision != request.draft || web.shared.state().0 != request.active
        || *web.draft_base.lock().unwrap() != request.active {
        return Err((StatusCode::CONFLICT, "The active graph or draft changed. Refresh before applying."));
    }
    let encoded = serde_json::to_vec(&draft.project)
        .map_err(|_| (StatusCode::UNPROCESSABLE_ENTITY, "Cannot serialize the draft"))?;
    if encoded.len() > MAX_STATE {
        return Err((StatusCode::PAYLOAD_TOO_LARGE, "The draft exceeds MPC project state capacity"));
    }
    let mut session = Session::new().map_err(|_| (StatusCode::INTERNAL_SERVER_ERROR, "Could not create the graph engine"))?;
    session.restore(draft.project.clone())
        .map_err(|_| (StatusCode::UNPROCESSABLE_ENTITY, "Invalid graph or dimmer patch"))?;
    let (reply, result) = oneshot::channel();
    web.shared.enqueue(Prepared { expected: request.active, session, reply })
        .map_err(|_| (StatusCode::CONFLICT, "The Master has another edit pending"))?;
    match tokio::time::timeout(Duration::from_secs(2), result).await {
        Ok(Ok(Ok(active))) => {
            *web.draft_base.lock().unwrap() = active;
            Ok(Json(json!({"active": active})))
        },
        Ok(Ok(Err(_))) => Err((StatusCode::CONFLICT, "The active graph changed")),
        _ => Err((StatusCode::SERVICE_UNAVAILABLE, "The Master has not acknowledged the edit")),
    }
}

#[no_mangle]
pub extern "C" fn schema_session_pin() -> u32 {
    let mut bytes = [0u8; 4];
    if getrandom::fill(&mut bytes).is_err() { return 0; }
    1000 + u32::from_ne_bytes(bytes) % 9000
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_start_web(handle: *const Handle, pin: u32) -> bool {
    let Some(handle) = handle.as_ref() else { return false };
    let mut server = handle.server.lock().unwrap();
    if server.is_some() { return true; }
    *server = Server::start(handle.shared.clone(), pin).ok();
    server.is_some()
}

#[no_mangle]
pub unsafe extern "C" fn schema_session_stop_web(handle: *const Handle) {
    if let Some(handle) = handle.as_ref() {
        drop(handle.server.lock().unwrap().take());
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use tower::ServiceExt;

    #[tokio::test]
    async fn commits_a_block_picker_batch_through_the_studio_router() {
        let session = Session::new().unwrap();
        let project = session.document().clone();
        let fixture = project.fixtures[0].id.clone();
        let draft = Runtime::start(project).unwrap();
        let studio = AppState::new(draft.controller.clone(), std::env::temp_dir(), Some("1234".into()));
        let router = server::router(studio).route_layer(from_fn(restrict_studio));
        let stack = schema_rs::scenic::parse(
            "name: Tap 1\nstack:\n  Modify.Value.Clamp:\n    in:\n      - Create.Value.Audio.PeakPower:\n          Slot: 1\n"
        ).unwrap();
        let request = Request::post("/api/command")
            .header(header::CONTENT_TYPE, "application/json")
            .header("x-schema-token", "1234")
            .body(Body::from(json!({
                "expected_revision": 0,
                "command": {
                    "type": "batch",
                    "commands": [{"type": "replace_layer", "fixture": fixture, "layer": 0, "stack": stack}]
                }
            }).to_string()))
            .unwrap();
        let response = router.oneshot(request).await.unwrap();
        assert_eq!(response.status(), StatusCode::OK);
        let updated = draft.controller.current();
        assert_eq!(updated.snapshot.revision, 1);
        assert_eq!(updated.project.content[&fixture][0].as_ref().unwrap().root.behavior, "Modify.Value.Clamp");
    }

    #[test]
    fn denies_batches_that_could_change_output() {
        let project = Session::new().unwrap();
        let (fixture, layers) = project.document().content.first_key_value().unwrap();
        let forbidden: Command = serde_json::from_value(json!({
            "type": "batch",
            "commands": [
                {"type": "replace_layer", "fixture": fixture, "layer": 0, "stack": layers[0]},
                {"type": "set_output", "config": project.document().output}
            ]
        })).unwrap();

        assert!(!allows_studio_command(&forbidden));
    }
}
