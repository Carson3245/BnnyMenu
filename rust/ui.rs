// ui.rs — BnnyMenu desktop terminal (eframe). Phosphor board: one dark surface,
// one green accent, one face (Consolas), one motion (rain). Left rail actions,
// 2x2 status cards, quiet log; every action is a job on its own thread.
use eframe::egui;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{channel, Receiver, Sender};
use std::sync::Arc;
use std::time::{Duration, Instant};

use crate::jobs::{self, Job};
use crate::rain::Rain;
use crate::win;

const BG: egui::Color32 = egui::Color32::from_rgb(4, 7, 5);
const PANEL: egui::Color32 = egui::Color32::from_rgb(9, 14, 10);
const PANEL_HI: egui::Color32 = egui::Color32::from_rgb(15, 24, 17);
const BORDER: egui::Color32 = egui::Color32::from_rgb(26, 44, 31);
const BORDER_HI: egui::Color32 = egui::Color32::from_rgb(54, 96, 64);
const TEXT: egui::Color32 = egui::Color32::from_rgb(206, 246, 214);
const MUTED: egui::Color32 = egui::Color32::from_rgb(122, 160, 132);
const DIM: egui::Color32 = egui::Color32::from_rgb(100, 135, 112);
const ACCENT: egui::Color32 = egui::Color32::from_rgb(58, 232, 110);
const ACCENT_HI: egui::Color32 = egui::Color32::from_rgb(122, 255, 162);
const ACCENT_LO: egui::Color32 = egui::Color32::from_rgb(34, 150, 71);
const ON_ACCENT: egui::Color32 = egui::Color32::from_rgb(3, 12, 6);
const AMBER: egui::Color32 = egui::Color32::from_rgb(224, 176, 66);
const RED: egui::Color32 = egui::Color32::from_rgb(255, 92, 92);
const LOG_BG: egui::Color32 = egui::Color32::from_rgb(6, 10, 7);
const LOG_TEXT: egui::Color32 = egui::Color32::from_rgb(178, 226, 190);
const SCAN: egui::Color32 = egui::Color32::from_rgb(6, 12, 8);

#[derive(Clone, Default)]
struct Status {
    shield: bool,
    selftest: bool,
    shield_build: u32,
    offsets_match: bool,
    game_found: bool,
    game_dir: String,
    game_running: bool,
    game_pid: u32,
    be_running: bool,
}

struct Board {
    rain: Rain,
    tx: Sender<String>,
    rx: Receiver<String>,
    busy: Arc<AtomicBool>,
    log: Vec<String>,
    status: Status,
    last_refresh: Instant,
    primary_flash: f32,
}

const LOG_MAX: usize = 400;

impl Board {
    fn new(cc: &eframe::CreationContext<'_>) -> Self {
        install_fonts(&cc.egui_ctx);
        cc.egui_ctx.set_visuals(egui::Visuals::dark());
        let (tx, rx) = channel();
        Self {
            rain: Rain::new(),
            tx,
            rx,
            busy: Arc::new(AtomicBool::new(false)),
            log: vec!["[*] BnnyMenu ready.".to_string()],
            status: Status::default(),
            last_refresh: Instant::now() - Duration::from_secs(5),
            primary_flash: 0.0,
        }
    }

    fn push(&mut self, line: String) {
        self.log.push(line);
        if self.log.len() > LOG_MAX {
            let n = self.log.len() - LOG_MAX;
            self.log.drain(0..n);
        }
    }

    fn drain(&mut self) {
        while let Ok(line) = self.rx.try_recv() {
            if line == "\0done" {
                self.busy.store(false, Ordering::Relaxed);
            } else {
                self.push(line);
            }
        }
    }

    fn start(&mut self, job: Job) {
        if self.busy.swap(true, Ordering::SeqCst) {
            return;
        }
        self.push("[*] job started".to_string());
        let tx = self.tx.clone();
        let busy = self.busy.clone();
        std::thread::spawn(move || {
            let emit = |s: String| {
                let _ = tx.send(s);
            };
            jobs::run(job, &emit);
            let _ = tx.send("\0done".to_string());
            busy.store(false, Ordering::Relaxed);
        });
    }

    fn refresh(&mut self) {
        if self.last_refresh.elapsed() < Duration::from_millis(900) {
            return;
        }
        self.last_refresh = Instant::now();
        let mut s = self.status.clone();
        let game = win::find_game_dir();
        s.game_found = game.is_some();
        s.game_dir = game
            .map(|p| p.to_string_lossy().into_owned())
            .unwrap_or_default();
        let (pid, _) = win::find_game_process();
        s.game_pid = pid;
        s.game_running = pid != 0;
        s.be_running = win::service_running("BEService");
        if !s.game_running {
            match jobs::ping_online() {
                Some(p) => {
                    s.shield = true;
                    s.shield_build = p.build;
                    s.offsets_match = p.flags & 1 != 0;
                    let (ok, _) = win::run_selftest(jobs::held());
                    s.selftest = ok;
                }
                None => {
                    s.shield = false;
                    s.shield_build = 0;
                    s.offsets_match = false;
                    s.selftest = false;
                }
            }
        }
        self.status = s;
    }
}

fn install_fonts(ctx: &egui::Context) {
    let mut fonts = egui::FontDefinitions::default();
    let dir = std::path::PathBuf::from(std::env::var("WINDIR").unwrap_or_else(|_| "C:\\Windows".into()))
        .join("Fonts");
    let mut loaded = false;
    for name in ["consola.ttf", "consolab.ttf"] {
        if let Ok(bytes) = std::fs::read(dir.join(name)) {
            let key = if name == "consolab.ttf" { "consolab" } else { "consolas" };
            fonts.font_data.insert(
                key.into(),
                Arc::new(egui::FontData::from_owned(bytes)),
            );
            let fam = if key == "consolas" { egui::FontFamily::Monospace } else { egui::FontFamily::Name("bold".into()) };
            fonts.families.entry(fam).or_default().insert(0, key.into());
            loaded = true;
        }
    }
    if loaded {
        if let Some(list) = fonts.families.get_mut(&egui::FontFamily::Proportional) {
            list.insert(0, "consolas".into());
        }
        ctx.set_fonts(fonts);
    }
}

impl eframe::App for Board {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let ctx = ui.ctx().clone();
        let _ = &ctx;
        self.drain();
        self.refresh();
        let now = ctx.input(|i| i.time);
        let dt = ctx.input(|i| i.stable_dt) as f32;

        let keys = ctx.input(|i| {
            (
                i.key_pressed(egui::Key::F5),
                i.key_pressed(egui::Key::R),
                i.key_pressed(egui::Key::Num1),
                i.key_pressed(egui::Key::Num2),
                i.key_pressed(egui::Key::Num3),
                i.key_pressed(egui::Key::Num4),
            )
        });
        if keys.0 {
            self.last_refresh = Instant::now() - Duration::from_secs(5);
            self.push("[*] refreshed".to_string());
        }
        if keys.1 {
            self.rain.toggle();
        }
        if keys.2 {
            self.start(Job::MapVerify);
        }
        if keys.3 {
            self.start(Job::Launch);
        }
        if keys.4 {
            self.start(Job::Inject);
        }
        if keys.5 {
            self.log.clear();
        }
        if self.primary_flash > 0.0 {
            self.primary_flash = (self.primary_flash - dt).max(0.0);
        }

        {
            {
                let rect = ui.max_rect();
                let p = ui.painter().clone();
                self.rain.paint(&p, rect, now, self.rain.enabled());
                let r = rect.shrink(24.0);
                let header = egui::Rect::from_min_max(r.min, egui::pos2(r.max.x, r.min.y + 46.0));
                self.paint_header(ui, &p, header);
                let body = egui::Rect::from_min_max(
                    egui::pos2(r.min.x, header.max.y + 10.0),
                    r.max,
                );
                let rail_w = 190.0;
                let rail = egui::Rect::from_min_max(body.min, egui::pos2(body.min.x + rail_w, body.max.y));
                let right = egui::Rect::from_min_max(
                    egui::pos2(rail.max.x + 14.0, body.min.y),
                    body.max,
                );
                self.paint_rail(ui, rail);
                let grid_h = 214.0;
                let grid = egui::Rect::from_min_max(
                    right.min,
                    egui::pos2(right.max.x, right.min.y + grid_h),
                );
                self.paint_cards(ui, &p, grid);
                let log = egui::Rect::from_min_max(
                    egui::pos2(right.min.x, grid.max.y + 12.0),
                    right.max,
                );
                self.paint_log(ui, &p, log);
            }
        }

        if self.busy.load(Ordering::Relaxed) {
            ctx.request_repaint_after(Duration::from_millis(80));
        } else {
            ctx.request_repaint_after(Duration::from_millis(250));
        }
    }
}

impl Board {
    fn paint_header(&self, ui: &mut egui::Ui, p: &egui::Painter, rect: egui::Rect) {
        p.text(
            rect.min + egui::vec2(48.0, 0.0),
            egui::Align2::LEFT_TOP,
            "BNNYMENU",
            egui::FontId::monospace(30.0),
            TEXT,
        );
        let y = rect.min.y + 40.0;
        p.line_segment(
            [egui::pos2(rect.min.x, y), egui::pos2(rect.max.x, y)],
            egui::Stroke::new(1.0, BORDER),
        );
        p.line_segment(
            [egui::pos2(rect.min.x, y), egui::pos2(rect.min.x + 96.0, y)],
            egui::Stroke::new(2.0, ACCENT),
        );
        let sub = format!(
            "terminal // v{} // shield {}",
            env!("CARGO_PKG_VERSION"),
            if self.status.shield { "online" } else { "offline" }
        );
        p.text(
            egui::pos2(rect.min.x, rect.min.y + 46.0),
            egui::Align2::LEFT_TOP,
            sub,
            egui::FontId::monospace(11.0),
            MUTED,
        );
        p.text(
            egui::pos2(rect.max.x, rect.min.y + 8.0),
            egui::Align2::RIGHT_TOP,
            "F5 refresh   R rain   1 map   2 launch   3 inject   4 clear",
            egui::FontId::monospace(10.0),
            DIM,
        );
        let _ = ui;
    }
}

impl Board {
    fn paint_rail(&mut self, ui: &mut egui::Ui, rect: egui::Rect) {
        let p = ui.painter().clone();
        p.rect_filled(rect, 0.0, PANEL);
        p.rect_stroke(rect, 0.0, egui::Stroke::new(1.0, BORDER), egui::StrokeKind::Inside);
        let mut y = rect.min.y + 12.0;
        let items: [(&str, Job, bool); 4] = [
            ("MAP & VERIFY", Job::MapVerify, true),
            ("LAUNCH GAME", Job::Launch, false),
            ("INJECT", Job::Inject, false),
            ("REFRESH", Job::MapVerify, false),
        ];
        for (i, (label, job, primary)) in items.into_iter().enumerate() {
            let r = egui::Rect::from_min_size(
                egui::pos2(rect.min.x + 10.0, y),
                egui::vec2(rect.width() - 20.0, 40.0),
            );
            let hovered = ui.rect_contains_pointer(r);
            if hovered && i == 0 {
                p.rect_stroke(r, 0.0, egui::Stroke::new(1.0, ACCENT_HI), egui::StrokeKind::Inside);
            }
            let resp = ui.put(r, egui::Button::new(
                egui::RichText::new(format!("{}. {}", i + 1, label))
                    .font(egui::FontId::monospace(12.0))
                    .color(if primary { ON_ACCENT } else if hovered { ACCENT_HI } else { TEXT }),
            ).fill(if primary { ACCENT } else if hovered { PANEL_HI } else { PANEL })
             .stroke(egui::Stroke::new(1.0, if primary { ACCENT_HI } else if hovered { BORDER_HI } else { BORDER })));
            if resp.clicked() && !self.busy.load(Ordering::Relaxed) {
                if i == 3 {
                    self.last_refresh = Instant::now() - Duration::from_secs(5);
                    self.push("[*] refreshed".to_string());
                } else {
                    self.start(job);
                }
            }
            y += 48.0;
        }
        y = rect.max.y - 158.0;
        p.line_segment(
            [egui::pos2(rect.min.x + 10.0, y), egui::pos2(rect.max.x - 10.0, y)],
            egui::Stroke::new(1.0, BORDER),
        );
        let state = if self.busy.load(Ordering::Relaxed) {
            ("BUSY", AMBER)
        } else {
            ("READY", ACCENT)
        };
        p.text(
            egui::pos2(rect.min.x + 14.0, y + 14.0),
            egui::Align2::LEFT_TOP,
            state.0,
            egui::FontId::monospace(18.0),
            state.1,
        );
        let tips = [
            "* jobs run in background",
            "* one shield per boot",
            "* no files written to game",
            "* Esc / Alt+F4 to quit",
        ];
        let mut ty = y + 44.0;
        for t in tips {
            p.text(
                egui::pos2(rect.min.x + 14.0, ty),
                egui::Align2::LEFT_TOP,
                t,
                egui::FontId::monospace(10.0),
                DIM,
            );
            ty += 16.0;
        }
    }
}

fn mix(a: egui::Color32, b: egui::Color32, t: f32) -> egui::Color32 {
    let f = |x: u8, y: u8| (x as f32 * t + y as f32 * (1.0 - t)) as u8;
    egui::Color32::from_rgb(f(a.r(), b.r()), f(a.g(), b.g()), f(a.b(), b.b()))
}

impl Board {
    fn paint_cards(&mut self, ui: &mut egui::Ui, p: &egui::Painter, rect: egui::Rect) {
        let s = self.status.clone();
        let cards: [(&str, String, String, egui::Color32, u8); 4] = [
            (
                "SHIELD",
                if s.shield { "ONLINE".into() } else { "OFFLINE".into() },
                if s.shield {
                    format!("build {} / {}", s.shield_build, if s.selftest { "offsets verified" } else { "SELF-TEST FAILED" })
                } else {
                    "driver not mapped".into()
                },
                if s.shield && s.selftest { ACCENT } else if s.shield { AMBER } else { DIM },
                if s.shield && s.selftest { 4 } else if s.shield { 2 } else { 1 },
            ),
            (
                "GAME FOLDER",
                if s.game_found { "FOUND".into() } else { "MISSING".into() },
                if s.game_found { s.game_dir.clone() } else { "Steam library not found".into() },
                if s.game_found { ACCENT } else { DIM },
                if s.game_found { 4 } else { 0 },
            ),
            (
                "GAME",
                if s.game_running { format!("PID {}", s.game_pid) } else { "CLOSED".into() },
                if s.game_running { "process alive".into() } else { "not running".into() },
                if s.game_running { AMBER } else { DIM },
                if s.game_running { 2 } else { 0 },
            ),
            (
                "BATTLEYE",
                if s.be_running { "RUNNING".into() } else { "STOPPED".into() },
                if s.be_running { "BEService is up".into() } else { "BEService is down".into() },
                if s.be_running { RED } else { ACCENT },
                if s.be_running { 4 } else { 1 },
            ),
        ];
        self.paint_card_grid(ui, p, rect, &cards);
    }

    fn paint_card_grid(&self, ui: &mut egui::Ui, p: &egui::Painter, rect: egui::Rect,
                       cards: &[(&str, String, String, egui::Color32, u8); 4]) {
        let gap = 12.0;
        let w = (rect.width() - gap) / 2.0;
        let h = (rect.height() - gap) / 2.0;
        for (i, (label, value, sub, color, lit)) in cards.iter().enumerate() {
            let x = rect.min.x + (i % 2) as f32 * (w + gap);
            let y = rect.min.y + (i / 2) as f32 * (h + gap);
            let r = egui::Rect::from_min_size(egui::pos2(x, y), egui::vec2(w, h));
            p.rect_filled(r, 0.0, PANEL);
            p.rect_stroke(r, 0.0, egui::Stroke::new(1.0, BORDER), egui::StrokeKind::Inside);
            // Segmented bar on the leading edge: four cells, lit = state.
            for c in 0..4 {
                let cr = egui::Rect::from_min_size(
                    egui::pos2(r.min.x + 10.0 + c as f32 * 22.0, r.min.y + 12.0),
                    egui::vec2(18.0, 4.0),
                );
                p.rect_filled(cr, 0.0, if c < *lit as usize { *color } else { mix(*color, PANEL, 0.18) });
            }
            // Corner ticks.
            let t = 6.0;
            let tick = egui::Stroke::new(1.0, mix(*color, BORDER, 0.55));
            for (ox, oy, sx, sy) in [
                (r.min.x, r.min.y, 1.0, 1.0),
                (r.max.x, r.min.y, -1.0, 1.0),
                (r.min.x, r.max.y, 1.0, -1.0),
                (r.max.x, r.max.y, -1.0, -1.0),
            ] {
                p.line_segment([egui::pos2(ox, oy), egui::pos2(ox + sx * t, oy)], tick);
                p.line_segment([egui::pos2(ox, oy), egui::pos2(ox, oy + sy * t)], tick);
            }
            p.text(egui::pos2(r.min.x + 10.0, r.min.y + 26.0), egui::Align2::LEFT_TOP, *label,
                   egui::FontId::monospace(10.0), MUTED);
            p.text(egui::pos2(r.min.x + 10.0, r.min.y + 46.0), egui::Align2::LEFT_TOP, value,
                   egui::FontId::monospace(24.0), *color);
            p.text(egui::pos2(r.min.x + 10.0, r.max.y - 26.0), egui::Align2::LEFT_TOP, sub,
                   egui::FontId::monospace(10.0), DIM);
        }
        let _ = ui;
    }

    fn paint_log(&mut self, ui: &mut egui::Ui, p: &egui::Painter, rect: egui::Rect) {
        p.rect_filled(rect, 0.0, LOG_BG);
        p.rect_stroke(rect, 0.0, egui::Stroke::new(1.0, BORDER), egui::StrokeKind::Inside);
        p.line_segment(
            [egui::pos2(rect.min.x, rect.min.y), egui::pos2(rect.min.x + 64.0, rect.min.y)],
            egui::Stroke::new(2.0, ACCENT),
        );
        p.text(egui::pos2(rect.min.x + 12.0, rect.min.y + 8.0), egui::Align2::LEFT_TOP, "LOG",
               egui::FontId::monospace(10.0), MUTED);
        let clip = p.with_clip_rect(rect.shrink2(egui::vec2(10.0, 6.0)));
        let line_h = 15.0;
        let rows = (((rect.height() - 30.0) / line_h).floor() as usize).max(1);
        let start = self.log.len().saturating_sub(rows);
        let mut y = rect.min.y + 26.0;
        for line in &self.log[start..] {
            let color = if line.starts_with("[+]") { ACCENT }
                else if line.starts_with("[-]") { RED }
                else if line.starts_with("[!") { AMBER }
                else { LOG_TEXT };
            clip.text(egui::pos2(rect.min.x + 12.0, y), egui::Align2::LEFT_TOP, line,
                      egui::FontId::monospace(11.0), color);
            y += line_h;
        }
        let _ = ui;
    }
}

pub fn run() -> eframe::Result<()> {
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([980.0, 680.0])
            .with_min_inner_size([860.0, 600.0])
            .with_app_id("BnnyMenu"),
        ..Default::default()
    };
    eframe::run_native(
        "BnnyMenu",
        options,
        Box::new(|cc| Ok(Box::new(Board::new(cc)))),
    )
}
