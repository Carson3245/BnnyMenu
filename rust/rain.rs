// rain.rs — two-layer digital rain behind the board. Deterministic columns,
// bright head, dark tail, never brighter than text.
use eframe::egui;

const RAIN: [egui::Color32; 6] = [
    egui::Color32::from_rgb(9, 22, 12),
    egui::Color32::from_rgb(13, 32, 17),
    egui::Color32::from_rgb(18, 46, 24),
    egui::Color32::from_rgb(26, 66, 34),
    egui::Color32::from_rgb(40, 104, 52),
    egui::Color32::from_rgb(74, 176, 88),
];

pub struct Rain {
    columns: Vec<Column>,
    glyphs: &'static [char],
    last: f64,
    enabled: bool,
}

struct Column {
    x: f32,
    y: f32,
    speed: f32,
    len: usize,
    seed: u32,
}

impl Rain {
    pub fn new() -> Self {
        let mut rng = 0x97e1_2026u32;
        let mut next = || {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            rng
        };
        let glyphs = "01<>[]{}#$%&*+=-/\\|:;emuMENUBnny";
        let chars: Vec<char> = glyphs.chars().collect();
        // Static slice: leak once; process-lifetime text.
        let chars: &'static [char] = Box::leak(chars.into_boxed_slice());
        let mut columns = Vec::new();
        for i in 0..64 {
            let seed = next();
            columns.push(Column {
                x: i as f32 * 22.0 + (seed % 9) as f32,
                y: -(((seed >> 8) % 400) as f32),
                speed: 18.0 + ((seed >> 4) % 44) as f32,
                len: 6 + ((seed >> 12) % 16) as usize,
                seed,
            });
        }
        Self {
            columns,
            glyphs: chars,
            last: 0.0,
            enabled: true,
        }
    }

    pub fn toggle(&mut self) {
        self.enabled = !self.enabled;
    }

    pub fn enabled(&self) -> bool {
        self.enabled
    }

    pub fn paint(&mut self, painter: &egui::Painter, rect: egui::Rect, now: f64, enabled: bool) {
        if !enabled {
            return;
        }
        let dt = if self.last == 0.0 {
            0.0
        } else {
            (now - self.last).clamp(0.0, 0.1)
        };
        self.last = now;
        if dt == 0.0 {
            return;
        }
        let font = egui::FontId::monospace(12.0);
        for (ci, col) in self.columns.iter_mut().enumerate() {
            col.y += col.speed * dt as f32;
            if col.y - (col.len as f32 * 16.0) > rect.height() {
                col.y = -16.0;
                col.seed = col.seed.wrapping_mul(1664525).wrapping_add(1013904223);
            }
            for row in 0..col.len {
                let y = col.y - (row as f32 * 16.0);
                if y < 0.0 || y > rect.height() {
                    continue;
                }
                let shade = if row == 0 {
                    5
                } else {
                    let t = 1.0 - row as f32 / col.len as f32;
                    ((t * 4.0) as usize).min(4).max(0)
                };
                let g = self.glyphs[((col.seed as usize)
                    .wrapping_add(ci * 31)
                    .wrapping_add(row * 17))
                    % self.glyphs.len()];
                let pos = egui::pos2(rect.left() + col.x, rect.top() + y);
                painter.text(
                    pos,
                    egui::Align2::LEFT_TOP,
                    g.to_string(),
                    font.clone(),
                    RAIN[shade],
                );
            }
        }
    }
}
