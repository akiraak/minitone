// リリース版では、コンソールのウィンドウを出さない。
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod devices;
mod settings;

use std::fs;
use std::collections::HashSet;
use std::path::PathBuf;
use std::time::Duration;

use devices::DeviceStatus;
use serde::Serialize;
use settings::EqState;
use tauri::menu::{Menu, MenuItem};
use tauri::tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent};
use tauri::{AppHandle, Emitter, Manager, WindowEvent};

/// 画面へ渡す、いまの状態。
#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct StatePayload {
    state: EqState,
    /// いまの出力デバイスに APO が付いているか、など。
    device: DeviceStatus,
    settings_path: String,
    max_tone_db: f64,
    max_volume_percent: f64,
    /// WIDTH と REVERB の、OFF を除いた段の数。
    width_levels: usize,
    reverb_levels: usize,
}

/// 設定のフォルダ。APO の登録のときに作られ、一般のユーザーが書ける。
fn config_dir() -> PathBuf {
    let program_data = std::env::var_os("ProgramData").unwrap_or_else(|| "C:\\ProgramData".into());
    PathBuf::from(program_data).join("akiraak-minitone").join("config")
}

fn settings_path() -> PathBuf {
    config_dir().join("settings.txt")
}

fn read_state() -> EqState {
    match fs::read_to_string(settings_path()) {
        Ok(text) => EqState::from_file_text(&text),
        Err(_) => EqState::flat(),
    }
}

/// 設定ファイルを書く。APO が書きかけを読まないよう、別のファイルに書いてから置き換える。
fn write_state(state: &EqState) -> Result<(), String> {
    let dir = config_dir();
    if !dir.is_dir() {
        return Err("The audio component is not installed (the settings folder is missing).".into());
    }
    let path = settings_path();
    let temporary = dir.join("settings.txt.tmp");
    fs::write(&temporary, state.to_file_text())
        .map_err(|e| format!("Cannot write the settings: {e}"))?;
    fs::rename(&temporary, &path)
        .map_err(|e| format!("Cannot replace the settings file: {e}"))?;
    Ok(())
}

#[tauri::command]
fn get_state() -> StatePayload {
    StatePayload {
        state: read_state(),
        device: devices::current_status(),
        settings_path: settings_path().to_string_lossy().into_owned(),
        max_tone_db: settings::MAX_TONE_DB,
        max_volume_percent: settings::MAX_VOLUME_PERCENT,
        width_levels: settings::WIDTH_LEVELS.len() - 1,
        reverb_levels: settings::REVERB_LEVELS.len() - 1,
    }
}

#[tauri::command]
fn set_state(state: EqState) -> Result<EqState, String> {
    let state = state.sanitized();
    write_state(&state)?;
    Ok(state)
}

/// いまの出力デバイスに APO を取り付ける（まだ付いていない出力デバイス全部に取り付ける）。
/// Windows の確認（UAC）が出る。終わったあとの状態を返す。
#[tauri::command]
async fn attach_device() -> Result<DeviceStatus, String> {
    tauri::async_runtime::spawn_blocking(|| {
        devices::attach_all_devices()?;
        let status = devices::current_status();
        if status.device_id.is_some() && !status.attached {
            return Err("Could not enable MiniTone on this device.".to_string());
        }
        Ok(status)
    })
    .await
    .map_err(|error| error.to_string())?
}

/// 出力デバイスの切り替わりを見張る。状態が変わったら画面に知らせる。
/// APO が付いていないデバイスを新しく見つけたときは、ウィンドウを前に出して気づかせる
/// （デバイス 1 つにつき、アプリの起動中に 1 回だけ）。
fn watch_devices(app: AppHandle) {
    std::thread::spawn(move || {
        let mut last: Option<DeviceStatus> = None;
        let mut announced: HashSet<String> = HashSet::new();
        loop {
            let status = devices::current_status();
            if last.as_ref() != Some(&status) {
                let _ = app.emit("device-changed", &status);
                if let Some(id) = &status.device_id {
                    if status.apo_registered && !status.attached && announced.insert(id.clone()) {
                        show_main_window(&app);
                    }
                }
                last = Some(status);
            }
            std::thread::sleep(Duration::from_secs(2));
        }
    });
}

fn show_main_window(app: &AppHandle) {
    if let Some(window) = app.get_webview_window("main") {
        let _ = window.show();
        let _ = window.unminimize();
        let _ = window.set_focus();
    }
}

/// トレイのメニューからの入り切り。設定ファイルを書き換え、画面にも知らせる。
fn toggle_enabled(app: &AppHandle) {
    let mut state = read_state();
    state.enabled = !state.enabled;
    if write_state(&state).is_ok() {
        let _ = app.emit("state-changed", &state);
    }
}

fn main() {
    tauri::Builder::default()
        // 重複起動を防ぐ。2 つ目のプロセスはすぐ終わり、動いている方のウィンドウを前に出す。
        // 2 つ目がトレイのアイコンなどを作る前に終わるよう、最初に登録する。
        .plugin(tauri_plugin_single_instance::init(|app, _args, _cwd| {
            show_main_window(app);
        }))
        .setup(|app| {
            let open = MenuItem::with_id(app, "open", "Open", true, None::<&str>)?;
            let toggle = MenuItem::with_id(app, "toggle", "Turn on / off", true, None::<&str>)?;
            let quit = MenuItem::with_id(app, "quit", "Quit", true, None::<&str>)?;
            let menu = Menu::with_items(app, &[&open, &toggle, &quit])?;

            let mut tray = TrayIconBuilder::with_id("main")
                .tooltip("MiniTone")
                .menu(&menu)
                .show_menu_on_left_click(false)
                .on_menu_event(|app, event| match event.id.as_ref() {
                    "open" => show_main_window(app),
                    "toggle" => toggle_enabled(app),
                    "quit" => app.exit(0),
                    _ => {}
                })
                .on_tray_icon_event(|tray, event| {
                    // 左クリックでウィンドウを出す。右クリックはメニュー。
                    if let TrayIconEvent::Click {
                        button: MouseButton::Left,
                        button_state: MouseButtonState::Up,
                        ..
                    } = event
                    {
                        show_main_window(tray.app_handle());
                    }
                });
            if let Some(icon) = app.default_window_icon() {
                tray = tray.icon(icon.clone());
            }
            tray.build(app)?;
            watch_devices(app.handle().clone());
            Ok(())
        })
        .on_window_event(|window, event| {
            // 閉じるボタンでは終了せず、トレイに残る。終了はトレイのメニューから。
            if let WindowEvent::CloseRequested { api, .. } = event {
                let _ = window.hide();
                api.prevent_close();
            }
        })
        .invoke_handler(tauri::generate_handler![get_state, set_state, attach_device])
        .run(tauri::generate_context!())
        .expect("failed to start the app");
}
